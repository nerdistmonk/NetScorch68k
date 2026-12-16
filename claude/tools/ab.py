"""Helpers for driving the guest Mac through AppleBridge.

Needs the AppleBridge host server running (control port 9001 on loopback).
Clicks, keys and screenshots use AppleBridge's own mcp.tools, found in the
AppleBridge clone named by $AB_DIR (default /root/work/AppleBridge).

    import sys; sys.path.insert(0, "NetScorch68k/claude/tools")
    from ab import *
    goto("http://10.0.2.2:8000/bg.html"); shot("/tmp/s.png")
"""
import base64, os, re, socket, sys, time

AB_DIR = os.environ.get("AB_DIR", "/root/work/AppleBridge")
sys.path.insert(0, AB_DIR)
from mcp import tools  # noqa: E402

ADDRESS_FIELD = (300, 53)
RELOAD = (66, 55)


def cmd(verb, timeout=30.0):
    """Send one verb; return (status, stdout text)."""
    s = socket.create_connection(("127.0.0.1", 9001), timeout=timeout)
    try:
        s.sendall((verb + "\n\n").encode("mac_roman"))
        s.shutdown(socket.SHUT_WR)
        d = b""
        while True:
            b = s.recv(65536)
            if not b:
                break
            d += b
    finally:
        s.close()
    r = d.decode("latin1")
    st = re.match(r"STATUS:(-?\d+)", r)
    m = re.search(r"STDOUT:(\d+)\r", r)
    out = r[m.end():m.end() + int(m.group(1))] if m else ""
    return (int(st.group(1)) if st else None), out


def readfile(path):
    """Data fork of a guest file, e.g. readfile("untitled:Global History")."""
    status, out = cmd("READFILE:" + path)
    if status != 0:
        raise OSError("READFILE %s: status %s %r" % (path, status, out[:80]))
    mb = base64.b64decode(out)  # MacBinary
    return mb[128:128 + int.from_bytes(mb[83:87], "big")]


def shot(path):
    open(path, "wb").write(base64.b64decode(tools.mac_screenshot()["image"]))


def click(x, y):
    tools.mac_click(x, y)


def goto(url, wait=8):
    """Type url into NetScorch's address field and press Return."""
    click(*ADDRESS_FIELD)
    time.sleep(1)
    for ch in url:
        tools.mac_key(key=ch)
    tools.mac_key(key="return")
    time.sleep(wait)


def reload(wait=8):
    click(*RELOAD)
    time.sleep(wait)
