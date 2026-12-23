#!/usr/bin/env python3
"""hotlinesrv: a fake Hotline server for testing NetScorch's hotline: code.

    hotlinesrv.py [PORT]

Guest login and folder lists only, on 127.0.0.1:PORT (default 5500). The top
folder holds awkward names; "Empty" is empty, "Slow" arrives a few bytes at a
time, "Locked" is refused with an error, "Huge" declares a reply too big to
take, and "Gone" closes the connection. The very first connection is dropped
before the greeting, as a busy server does.
"""
import socketserver
import struct
import sys
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 5500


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
        # The reply, an unasked-for transaction and the agreement at once.
        self.request.sendall(
            transaction(0, tid, [field(162, b"Test <Server>")], reply=True) +
            transaction(354, 1, [field(110, bytes(8))]) +
            transaction(109, 2, [field(101, b"Be nice.\rNo <spam> & such.")]))
        tran, tid, fields = self.request_in()
        assert tran == 200
        path, data, pos = [], fields.get(202), 2
        if data:
            for _ in range(struct.unpack(">H", data[:2])[0]):
                length = data[pos + 2]
                path.append(data[pos + 3:pos + 3 + length].decode("mac_roman"))
                pos += 3 + length
        path = tuple(path)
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


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    dropped = False


Server(("127.0.0.1", PORT), Handler).serve_forever()
