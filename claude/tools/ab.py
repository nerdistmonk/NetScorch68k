"""Helpers for driving the guest Mac through AppleBridge.

Needs the AppleBridge host server running (control port 9001 on loopback).
Clicks, keys and screenshots use AppleBridge's own mcp.tools, found in the
AppleBridge clone named by $AB_DIR (default /root/work/AppleBridge).

    import sys; sys.path.insert(0, "NetScorch68k/claude/tools")
    from ab import *
    goto("http://10.0.2.2:8000/bg.html"); shot("/tmp/s.png")

goto() and reload() wait for the status bar to say "Document: Done"
(wait_done) instead of sleeping a fixed time. Done is recognised by the
hash of a small status-bar screenshot, listed in done-refs.txt; a new
screen depth or font needs learn_done() once while the status bar shows
"Document: Done".
"""
import base64, hashlib, os, re, socket, sys, time

AB_DIR = os.environ.get("AB_DIR", "/root/work/AppleBridge")
sys.path.insert(0, AB_DIR)
from mcp import tools  # noqa: E402

ADDRESS_FIELD = (300, 53)
RELOAD = (66, 55)
STATUS = [4, 463, 120, 13]  # x, y, w, h: covers "Document : Done"
REFS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "done-refs.txt")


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


def status_hash():
    """Hash of the status bar's left end (a guest-side crop, cheap even on
    the IIci)."""
    r = tools.mac_screenshot(region=STATUS)
    return hashlib.sha1(base64.b64decode(r["image"])).hexdigest()[:16] \
        if r.get("success") else None


def _done_refs():
    try:
        return {l.split()[0] for l in open(REFS) if l.strip() and l[0] != "#"}
    except OSError:
        return set()


def learn_done(note=""):
    """Record the status bar as it is now as a Done state."""
    h = status_hash()
    if h and h not in _done_refs():
        with open(REFS, "a") as f:
            f.write("%s %s\n" % (h, note))
    return h


def wait_done(timeout=300, poll=2.0, start=6):
    """Wait for a load to finish; return the seconds taken, or None on
    timeout. First waits up to `start` s for the status bar to leave Done
    (a load that never visibly starts counts as finished at once)."""
    refs = _done_refs()
    if not refs:
        raise RuntimeError("no Done reference: run learn_done() once")
    t0 = time.time()
    while time.time() - t0 < start:
        if status_hash() not in refs:
            break
        time.sleep(0.5)
    else:
        return time.time() - t0
    while time.time() - t0 < timeout:
        time.sleep(poll)
        if status_hash() in refs:
            return time.time() - t0
    return None


def type_text(text, chunk=6, gap=0.12):
    """Type text losslessly. mac_type's 12-character TYPE chunks drop
    characters in NetScorch (each key posts down+up events, and 24 events
    overflow the Mac's 20-entry event queue); 6 never dropped any."""
    for i in range(0, len(text), chunk):
        tools._inject("TYPE:" + text[i:i + chunk], {})
        time.sleep(gap)


def goto(url, wait=None, timeout=300, poll=2.0):
    """Type url into NetScorch's address field and press Return, then wait
    for Done (or sleep `wait` seconds if given). Returns the load time.
    Cmd-A selects the old URL even when the field already has the caret
    (a click then only moves the caret, and typing went mid-URL)."""
    click(*ADDRESS_FIELD)
    time.sleep(0.5)
    tools.mac_key(key="a", modifiers=["command"])
    type_text(url)
    tools.mac_key(key="return")
    if wait is not None:
        time.sleep(wait)
        return None
    return wait_done(timeout, poll)


def open_url(url, wait=None, timeout=300, poll=2.0):
    """Like goto(), but sends NetScorch a Get URL ('GURL') Apple Event
    instead of typing: one bridge round trip whatever the URL's length.
    Raises if the event fails (NetScorch not running, or it refused it)."""
    def h(s):
        return s.encode("mac_roman").hex().upper()
    st, out = cmd("AESEND:%s:%s:%s:%s:120" % (
        h("NSRC"), h("GURL"), h("GURL"),
        base64.b64encode(url.encode("mac_roman")).decode("ascii")))
    if st != 0:
        raise RuntimeError("GURL failed: status %s %s" % (st, out.strip()))
    if wait is not None:
        time.sleep(wait)
        return None
    return wait_done(timeout, poll)


def reload(wait=None, timeout=300, poll=2.0):
    click(*RELOAD)
    if wait is not None:
        time.sleep(wait)
        return None
    return wait_done(timeout, poll)
