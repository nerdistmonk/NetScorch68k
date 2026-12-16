"""Ping the AppleBridge daemon every second, printing latency and result.

A guest app that hogs the CPU shows up as timeouts here.
"""
import socket, time


def ping(timeout=3.0):
    try:
        s = socket.create_connection(("127.0.0.1", 9001), timeout=timeout)
        s.sendall(b"PING\n\n")
        s.shutdown(socket.SHUT_WR)
        d = b""
        while True:
            b = s.recv(4096)
            if not b:
                break
            d += b
        s.close()
        return d.decode("latin1")
    except Exception as e:
        return "ERR " + type(e).__name__


while True:
    a = time.time()
    r = ping()
    b = time.time()
    ok = "STATUS:0" in r
    print("%s %5.2fs %s" % (time.strftime("%H:%M:%S"), b - a, "ok" if ok else repr(r[:60])), flush=True)
    time.sleep(max(0, 1 - (b - a)))
