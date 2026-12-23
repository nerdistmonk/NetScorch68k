"""A modern-behaving HTTP/1.1 test server: keep-alive, chunked HTML,
Content-Length for everything else. Logs request headers to stderr.
Chunked bodies split a CR from its LF across writes on purpose.
  /page.html?gz   gzip the page if the request accepts gzip
  /file?enc=KIND  encode any file whatever the request accepts: gzip, x-gzip,
                  gzip2 (two gzip members), zlib and raw (both labelled
                  deflate), corrupt (gzip with damaged data), trunc (gzip cut
                  in half); add &cl to send HTML with Content-Length, not chunked
  /redir?URL      301 to URL (default https://10.0.2.2:8001/)
  /redir302?URL   the same with 302; also /redir303, /redir307, /redir308
  /file?...&tecl  chunked HTML that also has a (wrong) Content-Length: 10
  /file?...&trailer  chunked HTML ending with trailers (Content-Type:
                  text/plain, Content-Length: 5, X-Sum), the last one split
                  across two writes
  /file?...&cl2   two different Content-Lengths (the second 5 more)
  /file?...&lm    send Last-Modified; If-Modified-Since gets a 304 that has
                  the full Content-Length but no body
  /file?...&cc=V  send Cache-Control: V (URL-decoded) before the Date header;
                  &age=N sends Age: N, &vary=F sends Vary: F, &exp=N sends
                  Expires N seconds from now (N may be negative)
  /file?...&fin   send the page (with Connection: keep-alive), then close the
                  connection, as an idle timeout would; &close says so with
                  Connection: close
  /204            a 204 with Content-Length: 30 and no body
  /echo           a page showing the request's method and body
  /auth/KIND/...  a page behind a login (user "user", password "pass"),
                  realm "modsrv KIND"; 401 until it's given. KIND: basic;
                  md5 (Digest, qop=auth); sha256 (Digest SHA-256); both
                  (Basic, then Digest MD5, then SHA-256, in one header; only
                  SHA-256 is accepted);
                  sess (SHA-256-sess); old (MD5, no qop, as RFC 2069);
                  stale (MD5, and the first right answer is called stale).
                  Asked for a full URL (GET http://host/auth/KIND/), modsrv
                  acts as a proxy: 407 and Proxy-Authenticate instead.
  /status/NNN     a page with status NNN; ?retry=V sends Retry-After: V
                  (%20 for spaces, so an HTTP-date works), &empty sends no
                  body, &close ends the body by closing (no Content-Length)
  /ranged/X?...   a page with Accept-Ranges that stalls after 200 bytes
                  until the client gives up (nethost -s), the first time
                  only (later plain GETs get it all); 304 to
                  If-Modified-Since; asked again with Range: 206 for the
                  rest, or with 416 a 416, or with 200 the whole page
                  (Range ignored); gif labels it image/gif
  /download/X?... a small file: type=T sets Content-Type (default
                  application/octet-stream), cd=V sends Content-Disposition: V
                  (URL-decoded; %XX bytes are sent as they are), enc=KIND
                  encodes it as /file's enc does, size=N makes it N bytes,
                  slow=S sends it 1 KB every S seconds
  /posts          text/plain: how many POSTs the server has had so far
  /tls            text/plain: how this connection's TLS began: "full" (a
                  full handshake), "resumed" (a resumed session) or "plain"
  /info100        a 100 Continue, then the page, in one write; also /info102,
                  /info103 (with a Link header); -split sends them 0.5 s apart
POST is accepted anywhere; the body (Content-Length only) is logged.
  /reset          close the connection with a RST at once
  /reset-late     the same after one second
  /cookies        a page showing the request's Cookie header; ?set also
                  sends Set-Cookie: site=1, and each ?c=V (URL-encoded)
                  Set-Cookie: V
CONNECT HOST:PORT opens a tunnel to HOST:PORT, as an https proxy does; its
reply sets a cookie (proxy=1), which a browser must ignore. CONNECT
auth.HOST:PORT wants the proxy login first (Basic, as /auth/basic/), with
another such cookie in the 407.
usage: modsrv.py DIR [PORT [TLSPORT:PEM ...]]   (PORT defaults to 8001)
Each TLSPORT:PEM also serves the same over TLS on TLSPORT, with the key and
certificate chain in the file PEM."""
import urllib.parse
import base64, hashlib, re
import gzip, os, zlib, struct, socket, ssl, sys, threading, time, mimetypes

ROOT = sys.argv[1]
PORT = int(sys.argv[2]) if len(sys.argv) > 2 else 8001
posts = 0
nonces = set()
stale_sent = set()            # header fields already sent stale=true
stalled = set()               # /ranged URLs already cut short
USER, PASS = "user", "pass"


def auth_check(path, method, headers, field="authorization"):
    """None if the request may see the page, else the 401's (or, for a
    proxy, 407's) challenges. field is the header the answer comes in."""
    kind = (path.split("/") + [""])[2]
    realm = "modsrv " + kind
    auth = ""
    for h in headers:
        if h.lower().startswith(field + ":"):
            auth = h.split(":", 1)[1].strip()
    basic = 'Basic realm="%s"' % realm
    if kind == "basic":
        if auth[:6].lower() == "basic " and base64.b64decode(auth[6:]) == b"user:pass":
            return None
        return [basic]
    algs = {"sha256": ["SHA-256"], "both": ["MD5", "SHA-256"], "sess": ["SHA-256-sess"]}.get(kind, ["MD5"])
    qop = kind != "old"
    stale = False
    if auth[:7].lower() == "digest ":
        p = dict((k.lower(), v1 or v2) for k, v1, v2 in
                 re.findall(r'(\w+)=(?:"((?:[^"\\]|\\.)*)"|([^\s,]*))', auth[7:]))
        alg = p.get("algorithm", "MD5")
        h = {"MD5": hashlib.md5, "SHA-256": hashlib.sha256,
             "SHA-256-sess": hashlib.sha256}.get(alg)
        n = p.get("nonce")
        ok = ["SHA-256"] if kind == "both" else algs
        if h and alg in ok and n in nonces and p.get("username") == USER and p.get("realm") == realm:
            H = lambda x: h(x.encode()).hexdigest()
            ha1 = H("%s:%s:%s" % (USER, realm, PASS))
            if alg.endswith("-sess"):
                ha1 = H("%s:%s:%s" % (ha1, n, p.get("cnonce", "")))
            ha2 = H("%s:%s" % (method, p.get("uri", "")))
            if qop:
                want = H("%s:%s:%s:%s:auth:%s" % (ha1, n, p.get("nc", ""), p.get("cnonce", ""), ha2))
            else:
                want = H("%s:%s:%s" % (ha1, n, ha2))
            if p.get("response") == want and (p.get("qop") == "auth") == qop:
                log("  digest ok: %s nc=%s" % (alg, p.get("nc")))
                if kind == "stale" and field not in stale_sent:
                    stale_sent.add(field)
                    stale = True
                else:
                    return None
    nonce = os.urandom(8).hex()
    nonces.add(nonce)
    ch = ['Digest realm="%s"%s, algorithm=%s, nonce="%s", opaque="x1"%s'
          % (realm, ', qop="auth"' if qop else "", a, nonce, ", stale=true" if stale else "")
          for a in algs]
    if kind == "both":
        return [", ".join([basic] + ch)]
    return ch


def log(*a):
    sys.stderr.write(" ".join(str(x) for x in a) + "\n")
    sys.stderr.flush()


def encode(kind, data):
    """Returns (Content-Encoding value, encoded bytes); the same bytes every
    time (no gzip timestamp)."""
    if kind == "gzip2":
        h = len(data) // 2
        return "gzip", gzip.compress(data[:h], mtime=0) + gzip.compress(data[h:], mtime=0)
    if kind == "zlib":
        return "deflate", zlib.compress(data)
    if kind == "raw":
        c = zlib.compressobj(wbits=-15)
        return "deflate", c.compress(data) + c.flush()
    g = gzip.compress(data, mtime=0)
    if kind == "corrupt":
        m = len(g) // 2
        return "gzip", g[:m] + bytes(b ^ 0x55 for b in g[m:m + 16]) + g[m + 16:]
    if kind == "trunc":
        return "gzip", g[:len(g) // 2]
    return ("x-gzip" if kind == "x-gzip" else "gzip"), g


def tunnel(conn, target):
    host, _, port = target.rpartition(":")
    try:
        up = socket.create_connection((host, int(port)), 5)
    except (OSError, ValueError) as e:
        conn.sendall(b"HTTP/1.1 502 Bad Gateway\r\nContent-Length: 0\r\n\r\n")
        log("  -> 502", e)
        return
    up.settimeout(None)
    conn.sendall(b"HTTP/1.1 200 Connection established\r\n"
                 b"Set-Cookie: proxy=1\r\n\r\n")
    log("  -> 200 tunnel to", target)

    def pipe(a, b):
        try:
            while True:
                d = a.recv(65536)
                if not d:
                    break
                b.sendall(d)
        except OSError:
            pass
        for x in (a, b):
            try:
                x.shutdown(socket.SHUT_RDWR)
            except OSError:
                pass

    t = threading.Thread(target=pipe, args=(up, conn), daemon=True)
    t.start()
    pipe(conn, up)
    t.join()
    up.close()


def handle(conn, addr):
    global posts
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
            if len(parts) >= 2 and parts[0] == "CONNECT":
                target = parts[1]
                if target.startswith("auth."):
                    target = target[5:]
                    ch = auth_check("/auth/basic/", "CONNECT", headers,
                                    "proxy-authorization")
                    if ch is not None:
                        body = b"<html><body><p>Proxy login first.</p></body></html>"
                        conn.sendall(("HTTP/1.1 407 Proxy Authentication Required\r\n"
                                      "Proxy-Authenticate: %s\r\nSet-Cookie: proxy407=1\r\n"
                                      "Content-Type: text/html\r\nContent-Length: %d\r\n\r\n"
                                      % (ch[0], len(body))).encode() + body)
                        log("  -> 407")
                        continue
                tunnel(conn, target)
                return
            if len(parts) < 2 or parts[0] not in ("GET", "HEAD", "POST"):
                conn.sendall(b"HTTP/1.1 400 Bad Request\r\nContent-Length: 0\r\n\r\n")
                log("  -> 400")
                continue
            body_in = b""
            for h in headers:
                if h.lower().startswith("content-length:"):
                    body_in = f.read(int(h.split(":", 1)[1]))
                    log("  body: %r" % body_in)
            if parts[0] == "POST":
                posts += 1
            path = parts[1].split("?")[0]
            proxy = path.startswith("http://")
            if proxy:
                path = "/" + path[7:].partition("/")[2]
            if path.startswith("/auth/"):
                ch = auth_check(path, parts[0], headers,
                                "proxy-authorization" if proxy else "authorization")
                if ch is None:
                    body = b"<html><head><title>In</title></head><body><p>Logged in.</p></body></html>"
                    conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
                                 b"Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n"
                                 % len(body) + body)
                    log("  -> 200 logged in")
                else:
                    st = "407 Proxy Authentication Required" if proxy else "401 Unauthorized"
                    body = b"<html><head><title>%s</title></head><body><p>Log in first.</p></body></html>" % st[:3].encode()
                    conn.sendall(("HTTP/1.1 %s\r\nContent-Type: text/html\r\n%s"
                                  "Content-Length: %d\r\n\r\n"
                                  % (st, "".join("%s: %s\r\n" % ("Proxy-Authenticate" if proxy else "WWW-Authenticate", c)
                                                 for c in ch), len(body))
                                  ).encode() + body)
                    log("  -> %s %s" % (st[:3], " / ".join(c.split(",")[0] for c in ch)))
                continue
            if path == "/cookies":
                ck = [h.split(":", 1)[1].strip() for h in headers
                      if h.lower().startswith("cookie:")]
                body = ("<html><body><p>Cookie: %s</p></body></html>"
                        % ("; ".join(ck) or "(none)")).encode()
                q = urllib.parse.urlsplit(parts[1]).query
                sets = [v for k, v in urllib.parse.parse_qsl(q) if k == "c"]
                if "set" in q.split("&"):
                    sets.insert(0, "site=1")
                conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n%s"
                             b"Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n"
                             % (b"".join(b"Set-Cookie: %s\r\n" % v.encode("latin-1")
                                         for v in sets),
                                len(body)) + body)
                log("  -> 200 cookies", ck)
                continue
            if path.startswith("/ranged/"):
                q = parts[1].split("?", 1)[1].split("&") if "?" in parts[1] else []
                body = (b"<html><head><title>Ranged</title></head><body><p>"
                        + b"0123456789" * 40 + b"</p></body></html>")
                rng = [h.split(":", 1)[1].strip() for h in headers
                       if h.lower().startswith("range:")]
                head = ("Content-Type: %s\r\nAccept-Ranges: bytes\r\n"
                        "Last-Modified: Wed, 21 Oct 2015 07:28:00 GMT\r\n"
                        % ("image/gif" if "gif" in q else "text/html"))
                if not rng and any(h.lower().startswith("if-modified-since:") for h in headers):
                    conn.sendall(b"HTTP/1.1 304 Not Modified\r\n\r\n")
                    log("  -> 304")
                    continue
                if not rng and parts[1] in stalled:
                    conn.sendall(("HTTP/1.1 200 OK\r\n%sContent-Length: %d\r\n\r\n"
                                  % (head, len(body))).encode() + body)
                    log("  -> 200 whole")
                    continue
                if not rng:
                    stalled.add(parts[1])
                    conn.sendall(("HTTP/1.1 200 OK\r\n%sContent-Length: %d\r\n\r\n"
                                  % (head, len(body))).encode() + body[:200])
                    log("  -> 200, waiting at 200 of %d" % len(body))
                    conn.settimeout(10)
                    try:
                        while conn.recv(4096):
                            pass
                    except OSError:
                        pass
                    return
                if "416" in q:
                    conn.sendall(("HTTP/1.1 416 Range Not Satisfiable\r\n"
                                  "Content-Range: bytes */%d\r\nContent-Length: 0\r\n\r\n"
                                  % len(body)).encode())
                    log("  -> 416")
                elif "200" in q:
                    conn.sendall(("HTTP/1.1 200 OK\r\n%sContent-Length: %d\r\n\r\n"
                                  % (head, len(body))).encode() + body)
                    log("  -> 200, Range ignored")
                else:
                    lo = int(rng[0].split("=")[1].split("-")[0])
                    conn.sendall(("HTTP/1.1 206 Partial Content\r\n%sContent-Range: bytes %d-%d/%d"
                                  "\r\nContent-Length: %d\r\n\r\n"
                                  % (head, lo, len(body) - 1, len(body), len(body) - lo)).encode()
                                 + body[lo:])
                    log("  -> 206 from %d" % lo)
                continue
            if path.startswith("/status/"):
                code = path[8:].strip("/")
                q = parts[1].split("?", 1)[1].split("&") if "?" in parts[1] else []
                body = b"" if "empty" in q else (
                    b"<html><head><title>%s</title></head><body><p>Status %s.</p></body></html>"
                    % (code.encode(), code.encode()))
                retry = [x[6:].replace("%20", " ") for x in q if x.startswith("retry=")]
                end = ("Connection: close\r\n" if "close" in q
                       else "Content-Length: %d\r\n" % len(body))
                conn.sendall(("HTTP/1.1 %s Status\r\nContent-Type: text/html\r\n%s%s\r\n"
                              % (code, "Retry-After: %s\r\n" % retry[0] if retry else "",
                                 end)).encode() + body)
                log("  -> %s" % code)
                if "close" in q:
                    return
                continue
            if path.startswith("/download/"):
                q = parts[1].split("?", 1)[1].split("&") if "?" in parts[1] else []
                opt = {}
                for x in q:
                    k, _, v = x.partition("=")
                    opt[k] = urllib.parse.unquote_to_bytes(v).decode("latin-1")
                body = b"Download body for %s.\n" % path.encode() * 4
                if "size" in opt:
                    body = (body * (int(opt["size"]) // len(body) + 1))[:int(opt["size"])]
                head = "Content-Type: %s\r\n" % opt.get("type", "application/octet-stream")
                if "cd" in opt:
                    head += "Content-Disposition: %s\r\n" % opt["cd"]
                if "enc" in opt:
                    ce, body = encode(opt["enc"], body)
                    head += "Content-Encoding: %s\r\n" % ce
                head = ("HTTP/1.1 200 OK\r\n%sContent-Length: %d\r\n\r\n"
                        % (head, len(body))).encode("latin-1")
                if "slow" in opt:
                    conn.sendall(head)
                    for i in range(0, len(body), 1024):
                        time.sleep(float(opt["slow"]))
                        conn.sendall(body[i:i + 1024])
                else:
                    conn.sendall(head + body)
                log("  -> 200 download")
                continue
            if path == "/posts":
                body = b"%d\n" % posts
                conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n"
                             b"Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n"
                             % len(body) + body)
                log("  -> 200 posts %d" % posts)
                continue
            if path == "/tls":
                body = (b"resumed\n" if getattr(conn, "session_reused", False)
                        else b"full\n" if isinstance(conn, ssl.SSLSocket)
                        else b"plain\n")
                conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/plain\r\n"
                             b"Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n"
                             % len(body) + body)
                log("  -> 200 tls %s" % body.decode().strip())
                continue
            if path == "/echo":
                body = ("<html><head><title>Echo</title></head><body><p>Method: %s</p>"
                        "<p>Body: %s</p></body></html>"
                        % (parts[0], body_in.decode("latin-1") or "(none)")).encode()
                conn.sendall(b"HTTP/1.1 200 OK\r\nContent-Type: text/html\r\n"
                             b"Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n"
                             % len(body) + body)
                log("  -> 200 echo %s" % parts[0])
                continue
            if path == "/204":
                conn.sendall(b"HTTP/1.1 204 No Content\r\nContent-Length: 30\r\n\r\n")
                log("  -> 204")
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
            if path == "/refresh":
                # ?<value>: a page with that (percent-decoded) Refresh header
                val = urllib.parse.unquote(parts[1].partition("?")[2])
                body = b"<html><body>refresh</body></html>"
                conn.sendall(("HTTP/1.1 200 OK\r\nRefresh: %s\r\nContent-Type: text/html\r\n"
                              "Cache-Control: no-store\r\nContent-Length: %d\r\n\r\n"
                              % (val, len(body))).encode("latin-1") + body)
                log("  -> 200 Refresh: %s" % val)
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
            query = parts[1].split("?", 1)[1].split("&") if "?" in parts[1] else []
            ce = ""
            if gz:
                data = gzip.compress(data)
                ce = "gzip"
            for q in query:
                if q.startswith("enc="):
                    ce, data = encode(q[4:], data)
            ceh = "Content-Encoding: %s\r\n" % ce if ce else ""
            pre = ""
            for q in query:
                k, _, v = q.partition("=")
                v = urllib.parse.unquote(v)
                if k == "cc":
                    pre += "Cache-Control: %s\r\n" % v
                elif k == "age":
                    ceh += "Age: %s\r\n" % v
                elif k == "vary":
                    ceh += "Vary: %s\r\n" % v
                elif k == "exp":
                    ceh += "Expires: %s\r\n" % time.strftime(
                        "%a, %d %b %Y %H:%M:%S GMT", time.gmtime(time.time() + int(v)))
            if "lm" in query:
                ceh += "Last-Modified: Mon, 01 Jun 1998 00:00:00 GMT\r\n"
                if any(h.lower().startswith("if-modified-since:") for h in headers):
                    conn.sendall(("HTTP/1.1 304 Not Modified\r\n%sDate: %s\r\n%s"
                                  "Content-Length: %d\r\n\r\n" % (pre, date, ceh, len(data))).encode())
                    log("  -> 304 with Content-Length %d" % len(data))
                    continue
            conn_h = "Connection: close" if "close" in query else "Connection: keep-alive"
            if "tecl" in query:
                ceh += "Content-Length: 10\r\n"
            if ctype == "text/html" and "cl" not in query:
                conn.sendall(("HTTP/1.1 200 OK\r\n%sDate: %s\r\nServer: modsrv\r\n"
                              "Content-Type: text/html; charset=utf-8\r\n%s"
                              "Transfer-Encoding: chunked\r\n%s\r\n\r\n"
                              % (pre, date, ceh, conn_h)).encode())
                for i in range(0, len(data), 700):
                    c = data[i:i + 700]
                    conn.sendall(b"%x\r\n" % len(c) + c + b"\r")
                    time.sleep(0.05)  # LF in a separate segment
                    conn.sendall(b"\n")
                    time.sleep(0.01)
                    if "badchunk" in query:  # no CRLF after the data
                        conn.sendall(b"oops")
                        break
                if "trailer" in query:
                    conn.sendall(b"0\r\nContent-Type: text/plain\r\nContent-Length: 5\r\nX-Su")
                    time.sleep(0.05)
                    conn.sendall(b"m: 1\r\n\r\n")
                else:
                    conn.sendall(b"0\r\n\r\n")
                log("  -> 200 chunked %s %d" % (ce or "identity", len(data)))
            else:
                conn.sendall(("HTTP/1.1 200 OK\r\n%sDate: %s\r\nServer: modsrv\r\n"
                              "Content-Type: %s\r\n%sContent-Length: %d\r\n%s"
                              "%s\r\n\r\n" % (pre, date, ctype, ceh, len(data),
                              "Content-Length: %d\r\n" % (len(data) + 5) if "cl2" in query else "",
                              conn_h)).encode()
                             + data)
                log("  -> 200 length %s %d" % (ce or "identity", len(data)))
            if "fin" in query or "close" in query:
                log("  -> closed by server")
                return
    except OSError as e:
        log("  conn error", e)
    finally:
        log("CLOSE by client after %d requests" % n)
        conn.close()


def handle_tls(ctx, conn, addr):
    try:
        conn = ctx.wrap_socket(conn, server_side=True)
    except (ssl.SSLError, OSError) as e:
        log("TLS handshake failed:", e)
        conn.close()
        return
    handle(conn, addr)


def serve(port, ctx=None):
    s = socket.socket()
    s.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    s.bind(("", port))
    s.listen(16)
    while True:
        c, a = s.accept()
        if ctx:
            threading.Thread(target=handle_tls, args=(ctx, c, a), daemon=True).start()
        else:
            threading.Thread(target=handle, args=(c, a), daemon=True).start()


for arg in sys.argv[3:]:
    tport, _, pem = arg.partition(":")
    tctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    tctx.load_cert_chain(pem)
    threading.Thread(target=serve, args=(int(tport), tctx), daemon=True).start()
serve(PORT)
