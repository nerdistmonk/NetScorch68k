"""Plain test web server on port 8000 that logs each request with its
Cookie header. usage: logsrv.py DIR"""
import http.server, functools, sys
class H(http.server.SimpleHTTPRequestHandler):
    def log_message(self, fmt, *a):
        sys.stderr.write("%s Cookie=%r\n" % (fmt % a, self.headers.get("Cookie")))
http.server.ThreadingHTTPServer(("", 8000), functools.partial(H, directory=sys.argv[1])).serve_forever()
