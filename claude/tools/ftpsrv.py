#!/usr/bin/env python3
"""A small FTP server for testing NetScorch's ftp: URLs.

    ftpsrv.py [PORT] [TESTPAGES]      (port 2121 by default)

Serves a fixed, made-up tree with fixed dates, so listings come out the same
every time. How the server behaves depends on who logs in:

    anonymous (any password)  MLSD, EPSV
    bob / secret              as anonymous, and can see /private
    old (no password)         no MLSD or EPSV: Unix LIST and PASV
    dos (no password)         no MLSD or EPSV: DOS LIST and PASV

The tree:
    /readme.txt  /notype  /empty.txt  /blob.bin  /pic.gif  /big.bin
    /slow.bin (sent 1 KB a second)  /link -> readme.txt
    /a b <&>".txt  /pub/inner.txt  /pub/deeper/x.txt  /pub/recent/new.txt
    /private/secret.txt (bob only)
"""
import os
import socket
import sys
import threading
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 2121
TP = sys.argv[2] if len(sys.argv) > 2 else os.path.join(
    os.path.dirname(os.path.abspath(__file__)), "..", "testpages")

OLD = time.mktime((2020, 12, 19, 19, 4, 0, 0, 0, -1))


def gif():
    try:
        with open(os.path.join(TP, "test.gif"), "rb") as f:
            return f.read()
    except OSError:
        return b"GIF89a\x01\x00\x01\x00\x00\x00\x00;"


FILES = {
    "/readme.txt": b"Hello from ftpsrv.\r\nSecond line.\r\n",
    "/notype": b"plain text with no extension\n",
    "/empty.txt": b"",
    "/blob.bin": bytes(range(256)) * 4,
    "/pic.gif": gif(),
    "/big.bin": bytes((i * 7) & 255 for i in range(300000)),
    "/slow.bin": b"s" * 65536,
    '/a b <&>".txt': b"odd name\n",
    "/pub/inner.txt": b"inner\n",
    "/pub/deeper/x.txt": b"x\n",
    "/pub/recent/new.txt": b"new\n",
    "/private/secret.txt": b"for bob\n",
}
DIRS = {"/", "/pub", "/pub/deeper", "/pub/recent", "/private"}
LINKS = {"/link": "readme.txt"}


def mtime(path):
    return time.time() - 86400 if path.startswith("/pub/recent/") else OLD


def children(d):
    out = []
    for p in sorted(set(FILES) | DIRS | set(LINKS)):
        if p != "/" and os.path.dirname(p) == d:
            out.append(p)
    return out


class Session(threading.Thread):
    def __init__(self, conn):
        super().__init__(daemon=True)
        self.c = conn
        self.f = conn.makefile("rb")
        self.user = None
        self.logged = False
        self.cwd = "/"
        self.pasv = None

    def reply(self, text):
        self.c.sendall((text + "\r\n").encode("latin-1"))

    def resolve(self, arg):
        p = arg if arg.startswith("/") else self.cwd.rstrip("/") + "/" + arg
        parts = []
        for x in p.split("/"):
            if x in ("", "."):
                continue
            if x == "..":
                if parts:
                    parts.pop()
            else:
                parts.append(x)
        p = "/" + "/".join(parts)
        if p.startswith("/private") and self.user != "bob":
            return None
        return p

    def legacy(self):
        return self.user in ("old", "dos")

    def run(self):
        try:
            self.reply("220-ftpsrv test server")
            self.reply("220 ready")
            while True:
                line = self.f.readline()
                if not line:
                    return
                line = line.decode("latin-1").rstrip("\r\n")
                cmd, _, arg = line.partition(" ")
                cmd = cmd.upper()
                sys.stderr.write("ftpsrv: %s\n" %
                                 ("PASS ****" if cmd == "PASS" else line))
                if not self.command(cmd, arg):
                    return
        except (OSError, ValueError):
            pass
        finally:
            self.c.close()

    def open_data(self):
        if not self.pasv:
            self.reply("425 Use PASV or EPSV first")
            return None
        s = self.pasv
        self.pasv = None
        s.settimeout(10)
        try:
            d, _ = s.accept()
        except OSError:
            self.reply("425 No data connection")
            return None
        finally:
            s.close()
        return d

    def listen(self):
        if self.pasv:
            self.pasv.close()
        self.pasv = socket.socket()
        self.pasv.bind(("0.0.0.0", 0))
        self.pasv.listen(1)
        return self.pasv.getsockname()[1]

    def fmt_unix(self, p):
        t = time.gmtime(mtime(p))
        if time.time() - mtime(p) < 180 * 86400:
            when = time.strftime("%b %d %H:%M", t)
        else:
            when = time.strftime("%b %d  %Y", t)
        name = os.path.basename(p)
        if p in DIRS:
            return "drwxr-xr-x   2 ftp      ftp          4096 %s %s" % (
                when, name)
        if p in LINKS:
            return "lrwxrwxrwx   1 ftp      ftp             %d %s %s -> %s" % (
                len(LINKS[p]), when, name, LINKS[p])
        return "-rw-r--r--   1 ftp      ftp      %8d %s %s" % (
            len(FILES[p]), when, name)

    def fmt_dos(self, p):
        when = time.strftime("%m-%d-%y  %I:%M%p", time.gmtime(mtime(p)))
        name = os.path.basename(p)
        if p in DIRS:
            return "%s       <DIR>          %s" % (when, name)
        return "%s %20d %s" % (when, len(FILES.get(p, b"")), name)

    def fmt_mlsd(self, p):
        when = time.strftime("%Y%m%d%H%M%S", time.gmtime(mtime(p)))
        name = os.path.basename(p)
        if p in DIRS:
            return "type=dir;modify=%s; %s" % (when, name)
        if p in LINKS:
            return "type=OS.unix=slink:%s;modify=%s; %s" % (
                LINKS[p], when, name)
        return "type=file;size=%d;modify=%s; %s" % (len(FILES[p]), when, name)

    def send_list(self, mlsd):
        d = self.open_data()
        if not d:
            return
        self.reply("150 Here comes the listing")
        lines = []
        if mlsd:
            lines.append("type=cdir;modify=20201219190400; .")
            lines.append("type=pdir;modify=20201219190400; ..")
        elif self.user == "old":
            lines.append("total 42")
        for p in children(self.cwd):
            if p.startswith("/private") and self.user != "bob":
                continue
            if mlsd:
                lines.append(self.fmt_mlsd(p))
            elif self.user == "dos":
                lines.append(self.fmt_dos(p))
            else:
                lines.append(self.fmt_unix(p))
        d.sendall("".join(l + "\r\n" for l in lines).encode("latin-1"))
        d.close()
        self.reply("226 Done")

    def command(self, cmd, arg):
        if cmd == "QUIT":
            self.reply("221 Bye")
            return False
        if cmd == "USER":
            self.user = arg
            self.logged = False
            if arg in ("old", "dos"):
                self.logged = True
                self.reply("230 Logged in")
            else:
                self.reply("331 Password please")
            return True
        if cmd == "PASS":
            if self.user == "anonymous" or (self.user == "bob" and
                                            arg == "secret"):
                self.logged = True
                self.reply("230-Welcome")
                self.reply("230 Logged in")
            else:
                self.reply("530 Login incorrect")
            return True
        if not self.logged:
            self.reply("530 Please log in")
            return True
        if cmd == "TYPE":
            self.reply("200 Type set" if arg.upper() in ("A", "I")
                       else "504 Bad type")
        elif cmd == "SIZE":
            p = self.resolve(arg)
            if p in FILES:
                self.reply("213 %d" % len(FILES[p]))
            else:
                self.reply("550 No such file")
        elif cmd == "CWD":
            p = self.resolve(arg)
            if p in DIRS:
                self.cwd = p
                self.reply("250 OK")
            else:
                self.reply("550 No such directory")
        elif cmd == "PWD":
            self.reply('257 "%s"' % self.cwd)
        elif cmd == "EPSV" and not self.legacy():
            self.reply("229 Entering Extended Passive Mode (|||%d|)" %
                       self.listen())
        elif cmd == "PASV":
            port = self.listen()
            # A bogus address: the client must use the control host.
            self.reply("227 Entering Passive Mode (10,99,99,99,%d,%d)" %
                       (port >> 8, port & 255))
        elif cmd == "MLSD" and not self.legacy():
            self.send_list(True)
        elif cmd == "LIST":
            self.send_list(False)
        elif cmd == "RETR":
            p = self.resolve(arg)
            if p in LINKS:
                p = self.resolve(LINKS[p])
            if p not in FILES:
                if self.pasv:
                    self.pasv.close()
                    self.pasv = None
                self.reply("550 %s: No such file" % arg)
                return True
            d = self.open_data()
            if not d:
                return True
            self.reply("150 Opening data connection")
            data = FILES[p]
            try:
                if p == "/slow.bin":
                    for i in range(0, len(data), 1024):
                        d.sendall(data[i:i + 1024])
                        time.sleep(1)
                else:
                    d.sendall(data)
                d.close()
                self.reply("226 Done")
            except OSError:
                d.close()
                self.reply("426 Transfer aborted")
        else:
            self.reply("502 Not implemented")
        return True


def main():
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("0.0.0.0", PORT))
    s.listen(8)
    while True:
        c, _ = s.accept()
        Session(c).start()


if __name__ == "__main__":
    main()
