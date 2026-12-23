#!/usr/bin/env python3
"""hotlinesrv: a fake Hotline server for testing NetScorch's hotline: code.

    hotlinesrv.py [PORT] [PEM]

With PEM (certificate chain and key), port 5600 also serves it over TLS,
with transfers on 5601; NetScorch knows TLS by the port. Its first
connection is dropped too.

Logins (guest, or one of ACCOUNTS), folder lists and downloads, on
127.0.0.1:PORT (default 5500), with file transfers on PORT+1. PORT+2 is the
same server with no guests. The top
folder holds awkward names; "Empty" is empty, "Slow" arrives a few bytes at a
time, "Locked" is refused with an error, "Huge" declares a reply too big to
take, and "Gone" closes the connection. FILES lists what can be downloaded,
in any folder: "Cut" stops halfway and "Garbled" isn't a file. The very first
connection is dropped before the greeting, as a busy server does. Fake
trackers, TRACKERS below, listen on port 5498.
"""
import socketserver
import ssl
import struct
import sys
import threading
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 5500

ACCOUNTS = {"bob": "secret", "ann smith": "p@:s", "nopass": ""}


def secret(data):
    return bytes(255 - b for b in data).decode("mac_roman")


def field(ftype, data):
    return struct.pack(">HH", ftype, len(data)) + data


def transaction(tran, tid, fields, reply=False, error=0, declared=None):
    body = struct.pack(">H", len(fields)) + b"".join(fields)
    size = len(body) if declared is None else declared
    return struct.pack(">BBHIIII", 0, reply, tran, tid, error, size,
                       size) + body


def entry(name, ftype=b"TEXT", size=0):
    name = name.encode("mac_roman")
    return field(200, ftype + b"ttxt" + struct.pack(">IIHH", size, 0, 0,
                                                     len(name)) + name)


def folder(name, items):
    return entry(name, b"fldr", items)


LISTS = {
    (): [folder("Software & Games", 2), folder("A/B <caf\u00e9> #1?", 1),
         folder("Empty", 0), folder("Slow", 1), folder("Locked", 0),
         folder("Huge", 0), folder("Gone", 0),
         entry("Read Me", b"TEXT", 812), entry("Picture", b"JPEG", 20480),
         entry("Archive.sit", b"SIT!", 3 * 1024 * 1024 + 200000),
         entry("Icon\r", b"????", 1)],
    ("Software & Games",): [folder("Deeper", 0), entry("Game", b"APPL", 1023)],
    ("A/B <caf\u00e9> #1?",): [entry("It worked")],
    ("Empty",): [],
    ("Slow",): [entry("Eventually")],
}


def fork(name, data):
    return name + struct.pack(">III", 0, 0, len(data)) + data


def flat_file(name, ftype, creator, data, rsrc=None, flags=0):
    name = name.encode("mac_roman")
    info = (b"AMAC" + ftype + creator + bytes(4) + struct.pack(">I", flags) +
            bytes(32) + bytes(16) + struct.pack(">HH", 0, len(name)) + name +
            bytes(2))
    forks = fork(b"INFO", info) + fork(b"DATA", data)
    if rsrc is not None:
        forks += fork(b"MACR", rsrc)
    return (b"FILP" + struct.pack(">H", 1) + bytes(16) +
            struct.pack(">H", 2 if rsrc is None else 3) + forks)


FILES = {
    "Read Me": flat_file("Read Me", b"TEXT", b"ttxt",
                         b"Hello from the server.\rCaf\x8e.\r"),
    "Picture": flat_file("Picture", b"JPEG", b"ogle",
                         b"\xff\xd8\xff\xe0" + bytes(20000)),
    "Caf\u00e9 Tool": flat_file("Caf\u00e9 Tool", b"APPL", b"Tool",
                                b"data fork", rsrc=b"R" * 40000,
                                flags=0x2401),
    "Empty.sit": flat_file("Empty.sit", b"SIT!", b"SIT!", b""),
    "Cut": flat_file("Cut", b"BINA", b"????", bytes(5000))[:3000],
    # A folder asked for as a file, as Mobius answers.
    "Slow": flat_file("Slow", b"fldr", b"n/a ", b""),
    "Garbled": b"This is not a flattened file at all.",
}


def names(data):
    """The names in a FilePath field."""
    found, pos = [], 2
    if data:
        for _ in range(struct.unpack(">H", data[:2])[0]):
            length = data[pos + 2]
            found.append(data[pos + 3:pos + 3 + length].decode("mac_roman"))
            pos += 3 + length
    return tuple(found)


class Handler(socketserver.BaseRequestHandler):
    def read(self, n):
        data = b""
        while len(data) < n:
            more = self.request.recv(n - len(data))
            if not more:
                raise EOFError
            data += more
        return data

    def request_in(self):
        _, _, tran, tid, _, size, _ = struct.unpack(">BBHIIII", self.read(20))
        body = self.read(size)
        fields, pos = {}, 2
        for _ in range(struct.unpack(">H", body[:2])[0]):
            ftype, length = struct.unpack(">HH", body[pos:pos + 4])
            fields[ftype] = body[pos + 4:pos + 4 + length]
            pos += 4 + length
        assert pos == size
        return tran, tid, fields

    def handle(self):
        try:
            self.serve()
        except (EOFError, ConnectionError):
            pass

    def serve(self):
        if not self.server.dropped:
            self.server.dropped = True
            return
        assert self.read(12) == b"TRTPHOTL\x00\x01\x00\x02"
        self.request.sendall(b"TRTP\0\0\0\0")
        tran, tid, fields = self.request_in()
        assert tran == 107 and fields[102] == b"NetScorch"
        if 105 in fields:
            user = secret(fields[105])
            ok = ACCOUNTS.get(user) == secret(fields[106])
        else:
            assert 106 not in fields
            user, ok = "guest", not self.server.members
        print("login", user, ok, file=sys.stderr, flush=True)
        if not ok:
            self.request.sendall(transaction(
                0, tid, [field(100, b"Incorrect login.")], reply=True,
                error=1))
            return
        # The reply, an unasked-for transaction and the agreement at once.
        self.request.sendall(
            transaction(0, tid, [field(162, b"Test <Server>")], reply=True) +
            transaction(354, 1, [field(110, bytes(8))]) +
            transaction(109, 2, [field(101, b"Be nice.\rNo <spam> & such.")]))
        tran, tid, fields = self.request_in()
        if tran == 202:
            tran, tid, fields = self.download(tid, fields)
        assert tran == 200
        path = names(fields.get(202))
        print(path, file=sys.stderr, flush=True)
        if path == ("Gone",):
            return
        if path == ("Huge",):
            self.request.sendall(transaction(0, tid, [], reply=True,
                                             declared=64 << 20))
            time.sleep(1)
            return
        if path not in LISTS:
            self.request.sendall(transaction(
                0, tid, [field(100, b"Cannot get file list.")], reply=True,
                error=1))
            return
        out = transaction(0, tid, LISTS[path], reply=True)
        if path == ("Slow",):
            for i in range(0, len(out), 3):
                self.request.sendall(out[i:i + 3])
                time.sleep(0.02)
        else:
            self.request.sendall(out)


    def download(self, tid, fields):
        """Sends a file's reference number and waits for the client to hang
        up. A file that isn't there is refused, and the next request is
        handed back."""
        name = fields[201].decode("mac_roman")
        print("get", names(fields.get(202)), name, file=sys.stderr, flush=True)
        if name not in FILES:
            self.request.sendall(transaction(
                0, tid, [field(100, b"Cannot download file.")], reply=True,
                error=1))
            return self.request_in()
        ref = struct.pack(">I", list(FILES).index(name) + 0x1000)
        reply = [field(107, ref), field(108, bytes(4)), field(207, bytes(4))]
        if name == "Picture":
            reply.append(field(116, struct.pack(">H", 1)))
        # The reply, and some chat for the client to ignore.
        self.request.sendall(transaction(0, tid, reply, reply=True) +
                             transaction(106, 3, [field(101, b"hi")]))
        while self.request.recv(4096):
            pass
        raise EOFError


class Transfer(Handler):
    def serve(self):
        magic, ref, size, rest = struct.unpack(">4sIII", self.read(16))
        assert magic == b"HTXF" and size == 0 and rest == 0
        data = list(FILES.values())[ref - 0x1000]
        for i in range(0, len(data), 7000):
            self.request.sendall(data[i:i + 7000])
            time.sleep(0.01)


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    dropped = False
    members = False


class Members(Server):
    dropped = True
    members = True


class TLSServer(Server):
    def get_request(self):
        sock, addr = super().get_request()
        # The handshake is left to the handler's thread.
        return self.tls.wrap_socket(sock, server_side=True,
                                    do_handshake_on_connect=False), addr


def listing(addr, port, users, name, desc=""):
    name, desc = name.encode("mac_roman"), desc.encode("mac_roman")
    return (bytes(map(int, addr.split("."))) +
            struct.pack(">HHHB", port, users, 0, len(name)) + name +
            bytes([len(desc)]) + desc)


def batch(total, servers):
    body = b"".join(servers)
    return struct.pack(">HHHH", 1, len(body) + 4, total, len(servers)) + body


SERVERS = [
    listing("127.0.0.1", PORT, 1, "Test <Server>", "Be nice & such."),
    listing("0.0.0.0", 0, 0, "------------"),
    listing("10.1.2.3", 5500, 0, "Caf\u00e9 \"Mac\""),
    listing("192.168.200.255", 65535, 65535, "", "No name\rtwo lines"),
    listing("10.0.0.9", 6000, 12, "Last"),
]


def plenty(n):
    out = b""
    for i in range(0, n, 100):
        out += batch(n, [listing("10.0.%d.%d" % divmod(j, 256), 5500, 0,
                                 "Server %d" % j)
                         for j in range(i, min(i + 100, n))])
    return out


# The app knows a tracker by its port, so there is only one, and it answers
# each request in turn with the next of these.
TRACKERS = [
    b"HTRK\0\1" + batch(5, SERVERS[:3]) + batch(5, SERVERS[3:]),
    b"HTRK\0\1" + batch(5, SERVERS[:3]) + batch(5, SERVERS[3:]),
    b"HTRK\0\1" + batch(9, SERVERS[:2])[:-3],  # cut short
    b"HTTP/1.0 400 Bad Request\r\n\r\n",
    b"HTRK\0\1" + batch(0, []),
    b"HTRK\0\1" + plenty(2100),
]


class Tracker(Handler):
    def serve(self):
        assert self.read(6) == b"HTRK\x00\x01"
        data = TRACKERS[self.server.asked % len(TRACKERS)]
        self.server.asked += 1
        step = 7 if len(data) < 500 else 7000
        for i in range(0, len(data), step):
            self.request.sendall(data[i:i + step])
            time.sleep(0.005)


tracker = Server(("127.0.0.1", 5498), Tracker)
tracker.asked = 0
threading.Thread(target=tracker.serve_forever, daemon=True).start()
transfers = Server(("127.0.0.1", PORT + 1), Transfer)
threading.Thread(target=transfers.serve_forever, daemon=True).start()
members = Members(("127.0.0.1", PORT + 2), Handler)
members_transfers = Server(("127.0.0.1", PORT + 3), Transfer)
for server in (members, members_transfers):
    threading.Thread(target=server.serve_forever, daemon=True).start()
if len(sys.argv) > 2:
    TLSServer.tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    TLSServer.tls.load_cert_chain(sys.argv[2])
    for server in (TLSServer(("127.0.0.1", 5600), Handler),
                   TLSServer(("127.0.0.1", 5601), Transfer)):
        threading.Thread(target=server.serve_forever, daemon=True).start()
Server(("127.0.0.1", PORT), Handler).serve_forever()
