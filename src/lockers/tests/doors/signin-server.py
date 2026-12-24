#!/usr/bin/env python3
"""A made-up sign-in page for testing Lockers' doors (madeup.c), run on the
computer the test machine runs on (only on its own addresses: QEMU's guests
reach it at 10.0.2.2).

  python3 signin-server.py [PORT]      (8765 by default)

GET /authorize?app=…&redirect_uri=…&state=…  shows "Allow Tally CLI?" or
"Sign in to Quillmate" with an Allow button; Allow sends the browser to
redirect_uri with ?code=…&state=… (http://localhost:…/callback for tally,
quillmate://auth/done for Quillmate). ?auto=1 skips the button (scripts).
Only localhost and quillmate:// return addresses are sent to. Every request
is printed, so the test can see what came."""
import html
import http.server
import secrets
import sys
import urllib.parse

ALLOWED = ("http://localhost:", "http://127.0.0.1:", "http://[::1]:", "quillmate://")


class Page(http.server.BaseHTTPRequestHandler):
    def send(self, code, body, headers=()):
        data = body.encode()
        self.send_response(code)
        self.send_header("Content-Type", "text/html; charset=utf-8")
        self.send_header("Content-Length", str(len(data)))
        for k, v in headers:
            self.send_header(k, v)
        self.end_headers()
        self.wfile.write(data)

    def do_GET(self):
        u = urllib.parse.urlsplit(self.path)
        q = dict(urllib.parse.parse_qsl(u.query))
        app = q.get("app", "")
        back = q.get("redirect_uri", "")
        state = q.get("state", "")
        if u.path == "/done":
            return self.send(200, "<!doctype html><title>Signed in · Quillmate</title><body style='font:16px sans-serif;margin:3em'>"
                                  "<h1>You’re signed in</h1><p>You can go back to Quillmate now. This tab can be closed.</p>")
        if u.path not in ("/authorize", "/allow"):
            return self.send(404, "<h1>Not here</h1>")
        if not back.startswith(ALLOWED) or not state:
            return self.send(400, "<h1>That return address isn’t one this page sends to</h1>")
        if u.path == "/allow" or q.get("auto") == "1":
            code = "madeup-" + secrets.token_hex(6)
            sep = "&" if "?" in back else "?"
            to = back + sep + urllib.parse.urlencode({"code": code, "state": state})
            print("sign-in for", app, "->", to, flush=True)
            return self.send(302, f"<a href='{html.escape(to)}'>Back to {html.escape(app)}</a>", [("Location", to)])
        title = "Allow Tally CLI?" if app == "tally" else "Sign in to Quillmate"
        allow = "/allow?" + urllib.parse.urlencode({"app": app, "redirect_uri": back, "state": state})
        self.send(200, f"""<!doctype html><title>{title}</title>
<body style="font:15px sans-serif;background:#F4F2FA;margin:0;display:flex;align-items:center;justify-content:center;height:100vh">
<div style="background:#fff;border-radius:14px;padding:32px 36px;width:360px;box-shadow:0 8px 30px rgba(0,0,0,.08)">
<h1 style="font-size:20px;margin:0 0 8px">{title}</h1>
<p style="color:#5B5670;line-height:1.5">A made-up sign-in page for testing. Allow sends you back to
<code>{html.escape(back)}</code>.</p>
<a id="allow" href="{html.escape(allow)}" style="display:block;text-align:center;background:#6D28D9;color:#fff;
text-decoration:none;border-radius:8px;padding:11px;font-weight:600">Allow</a></div>""")

    def log_message(self, fmt, *args):
        print(self.address_string(), fmt % args, flush=True)


if __name__ == "__main__":
    port = int(sys.argv[1]) if len(sys.argv) > 1 else 8765
    http.server.ThreadingHTTPServer(("127.0.0.1", port), Page).serve_forever()
