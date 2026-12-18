"""A modern-behaving HTTP/1.1 test server: keep-alive, chunked HTML,
Content-Length for everything else. Logs request headers to stderr.
Chunked bodies split a CR from its LF across writes on purpose.
  /page.html?gz   gzip the page if the request accepts gzip
  /redir?URL      301 to URL (default https://10.0.2.2:8001/)
  /redir302?URL   the same with 302; also /redir303, /redir307, /redir308
  /echo           a page showing the request's method and body
  /info100        a 100 Continue, then the page, in one write; also /info102,
                  /info103 (with a Link header); -split sends them 0.5 s apart
POST is accepted anywhere; the body (Content-Length only) is logged.
  /reset          close the connection with a RST at once
  /reset-late     the same after one second
usage: modsrv.py DIR [PORT]   (PORT defaults to 8001)"""
import gzip, os, struct, socket, sys, threading, time, mimetypes

ROOT = sys.argv[1]
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 8001


def log(*a):
    sys.stderr.write(" ".join(str(x) for x in a) + "\n")
    sys.stderr.flush()


def handle(conn, addr):
    f = conn.makefile("rb")
    n = 0
    try:
        while True:
            line = f.readline()
            if not line:
                return
            req = line.decode("latin-1").rstrip("\r\n")
            if not req:
                continue
            headers = []
            while True:
                h = f.readline().decode("latin-1").rstrip("\r\n")
                if not h:
                    break
                headers.append(h)
            n += 1
            log("REQ#%d %s | %s" % (n, req, " | ".join(headers)))
            parts = req.split()
            if len(parts) < 2 or parts[0] not in ("GET", "HEAD", "POST"):
                conn.sendall(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n")
                log("  -> 400")
                continue
            body_in = b""
            for h in headers:
                if h.lower().startswith("content-length:"):
                    body_in = f.read(int(h.split(":", 1)[1]))
                    log("  body: %r" % body_in)
            path = parts[1].split("?")[0]
            if path == "/echo":
                body = ("<html><head><title>Echo</title></head><body><p>Method: %s</p>"
                        "<p>Body: %s</p></body></html>"
                        % (parts[0], body_in.decode("latin-1") or "(none)")).encode()
                conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
                             b"Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n"
                             % len(body) + body)
                log("  -> 200 echo %s" % parts[0])
                continue
            if path.startswith("/reset"):
                if "late" in path:
                    time.sleep(1)
                conn.setsockopt(socket.SOL_SOCKET, socket.SO_LINGER, struct.pack("ii", 1, 0))
                log("  -> RST")
                conn.close()
                return
            if path.startswith("/info"):
                code = int(path[5:8])
                interim = {100: "100 Continue\r\n", 102: "102 Processing\r\n",
                           103: "103 Early Hints\r\nLink: </test.gif>; rel=preload\r\n"}[code]
                body = b"<html><head><title>After %d</title></head><body><p>The page after a %d.</p></body></html>" % (code, code)
                final = (b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\nCache-Control: no-store\r\n"
                         b"Content-Length: %d\r\n\r\n" % len(body)) + body
                first = ("HTTP/1.1 " + interim + "\r\n").encode()
                if path.endswith("-split"):
                    conn.sendall(first)
                    time.sleep(0.5)
                    conn.sendall(final)
                else:
                    conn.sendall(first + final)
                log("  -> %d then 200%s" % (code, " split" if path.endswith("-split") else ""))
                continue
            if path.startswith("/redir"):
                q = parts[1].split("?", 1)[1] if "?" in parts[1] else "https://10.0.2.2:8001/"
                code = int(path[6:9]) if path[6:9].isdigit() else 301
                body = b"<html><body>moved</body></html>"
                conn.sendall(("HTTP/1.1 %d Moved\r\nLocation: %s\r\nContent-Type: text/html\r\n"
                              "Content-Length: %d\r\nConnection: keep-alive\r\n\r\n"
                              % (code, q, len(body))).encode() + body)
                log("  -> %d %s" % (code, q))
                continue
            if path.endswith("/"):
                path += "index.html"
            fp = os.path.join(ROOT, path.lstrip("/"))
            if not os.path.isfile(fp):
                body = b"<html><body>not found</body></html>"
                conn.sendall(b"HTTP/1.1 404 Not Found\r\nContent-Type: text/html\r\n"
                             b"Content-Length: %d\r\n\r\n" % len(body) + body)
                log("  -> 404")
                continue
            data = open(fp, "rb").read()
            ctype = mimetypes.guess_type(fp)[0] or "application/octet-stream"
            date = time.strftime("%a, %d %b %Y %H:%M:%S GMT", time.gmtime())
            gz = ctype == "text/html" and "?gz" in parts[1] and any(
                h.lower().startswith("accept-encoding:") and "gzip" in h.lower() for h in headers)
            if gz:
                data = gzip.compress(data)
            if ctype == "text/html":
                conn.sendall(("HTTP/1.1 200 OK\r\nDate: %s\r\nServer: modsrv\r\n"
                              "Content-Type: text/html; charset=utf-8\r\n%s"
                              "Transfer-Encoding: chunked\r\nConnection: keep-alive\r\n\r\n"
                              % (date, "Content-Encoding: gzip\r\n" if gz else "")).encode())
                for i in range(0, len(data), 700):
                    c = data[i:i + 700]
                    conn.sendall(b"%x\r\n" % len(c) + c + b"\r")
                    time.sleep(0.05)  # LF in a separate segment
                    conn.sendall(b"\n")
                    time.sleep(0.01)
                conn.sendall(b"0\r\n\r\n")
                log("  -> 200 chunked%s %d" % (" gzip" if gz else "", len(data)))
            else:
                conn.sendall(("HTTP/1.1 200 OK\r\nDate: %s\r\nServer: modsrv\r\n"
                              "Content-Type: %s\r\nContent-Length: %d\r\n"
                              "Connection: keep-alive\r\n\r\n" % (date, ctype, len(data))).encode()
                             + data)
                log("  -> 200 length %d" % len(data))
    except OSError as e:
        log("  conn error", e)
    finally:
        log("CLOSE by client after %d requests" % n)
        conn.close()


s = socket.socket()
s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
s.bind(("", PORT))
s.listen(16)
while True:
    c, a = s.accept()
    threading.Thread(target=handle, args=(c, a), daemon=True).start()
