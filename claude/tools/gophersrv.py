#!/usr/bin/env python3
"""gophersrv: a Gopher (RFC 1436) server for testing NetScorch's gopher: code.

    gophersrv.py [PORT] [TESTPAGES] [NAME] [PEM]

Serves a fixed set of items on 127.0.0.1:PORT (default 7070); TESTPAGES
(default claude/testpages) supplies the image. Menus name the server as NAME
(default 127.0.0.1): give 10.0.2.2 for a browser in the emulator. With PEM (certificate chain and key) it
speaks TLS (gophers://). Selectors:

    ""            the main menu: every kind of item, info lines, hostile names
    /text         a text item, dot-terminated, with a "." line inside it
    /raw          a text item with no terminator, as many servers send
    /search       a search: replies with a menu naming the words it got
    /page.html    an HTML item
    /pic.gif      a GIF
    /blob.bin     4000 bytes of binary
    /empty        nothing at all
    /long         a menu whose lines run past 4096 bytes
    /slow         a menu sent a few bytes at a time
"""
import os
import socketserver
import ssl
import sys
import time

PORT = int(sys.argv[1]) if len(sys.argv) > 1 else 7070
PAGES = sys.argv[2] if len(sys.argv) > 2 else os.path.join(
    os.path.dirname(os.path.abspath(__file__)), "..", "testpages")
HOST = "127.0.0.1"
NAME = sys.argv[3] if len(sys.argv) > 3 else HOST


def item(t, name, sel, host=NAME, port=None):
    return "%s%s\t%s\t%s\t%s\r\n" % (t, name, sel, host,
                                       PORT if port is None else port)


def info(text):
    return "i%s\t\terror.host\t1\r\n" % text


def menu():
    return (info("Welcome to the NetScorch test hole") +
            info("  /\\_/\\   <ascii & art>") +
            item("0", "A text file", "/text") +
            item("0", "Raw text, no terminator", "/raw") +
            item("1", "A sub menu", "/sub") +
            item("7", "Search here", "/search") +
            item("h", "An HTML page", "/page.html") +
            item("h", "Link to the web", "URL:http://example.com/") +
            item("h", "Bad link", "URL:javascript:alert(1)") +
            item("g", "A GIF", "/pic.gif") +
            item("I", "An image", "/pic.gif") +
            item("9", "A binary", "/blob.bin") +
            item("8", "A telnet session", "", "bbs.example.com", 23) +
            item("0", "Spaces & <tags> \"quoted\"", "/a b?c#d") +
            item("1", "Other port", "/", NAME, 7071) +
            item("1", "Bad host", "/", "evil\"host", 70) +
            item("3", "An error line", "") +
            "\r\n" +
            "1Short line\r\n" +
            ".\r\n" +
            info("after the end"))


def body(sel):
    if sel == "":
        return menu().encode()
    if sel == "/sub":
        return (item("0", "Back to text", "/text") + ".\r\n").encode()
    if sel == "/text":
        return b"Line one\r\n.\r\nLine three <b>\r\n..double\r\n.\r\n"
    if sel == "/raw":
        return b"raw text\nno terminator"
    if sel.startswith("/search\t"):
        words = sel.split("\t", 1)[1]
        return (info("You searched for: " + words) + ".\r\n").encode()
    if sel == "/page.html":
        return b"<html><title>Gopher HTML</title><p>Hello from gopher</html>"
    if sel == "/pic.gif":
        with open(os.path.join(PAGES, "test.gif"), "rb") as f:
            return f.read()
    if sel == "/blob.bin":
        return bytes(i % 251 for i in range(4000))
    if sel == "/empty":
        return b""
    if sel == "/long":
        return (item("0", "x" * 9000, "/text") +
                item("0", "after long", "/text") + ".\r\n").encode()
    if sel == "/slow":
        return None
    if sel == "/a b?c#d":
        return b"odd selector ok\r\n.\r\n"
    return (item("3", "No such selector: " + sel, "") + ".\r\n").encode()


class Handler(socketserver.StreamRequestHandler):
    def handle(self):
        line = self.rfile.readline(8192).decode("latin-1")
        sel = line.rstrip("\r\n")
        sys.stderr.write("gophersrv: %r\n" % sel)
        data = body(sel)
        if data is None:
            for part in menu():
                self.wfile.write(part.encode())
                self.wfile.flush()
                time.sleep(0.002)
            return
        self.wfile.write(data)


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True
    tls = None

    def get_request(self):
        sock, addr = super().get_request()
        if self.tls:
            sock = self.tls.wrap_socket(sock, server_side=True,
                                        do_handshake_on_connect=False)
        return sock, addr


if __name__ == "__main__":
    if len(sys.argv) > 4:
        Server.tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        Server.tls.load_cert_chain(sys.argv[4])
    Server((HOST, PORT), Handler).serve_forever()
