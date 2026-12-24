#!/usr/bin/env python3
"""A stand-in for Outlook's IMAP (outlook.office365.com:993), for Mail's
testStandIn: XOAUTH2 only, and Outlook's own answers.

    open@…      opens (OK)
    flaky@…     "authenticated but not connected" every other try, then opens
    bad@…       "NO AUTHENTICATE failed." (a token Outlook doesn't take)
    anyone else "NO User is authenticated but not connected."

The token must be "good-token". It makes a test authority and a certificate
for localhost in DIR, and DIR/bundle.pem (the system's authorities and this
one) for the tests to trust, which Mail takes only from
/etc/ssl/certs/ca-certificates.crt; so, in the build VM:

    python3 src/mail/tests/standin-imap.py /tmp/standin 8993 &
    unshare -Urm sh -c 'mount --bind /tmp/standin/bundle.pem /etc/ssl/certs/ca-certificates.crt &&
        ZIRAH_MAIL_STANDIN_IMAP=localhost:8993 BUILD/zirah-mail-tests SAMPLES'
"""
import base64
import os
import socketserver
import ssl
import subprocess
import sys
import threading

folder, port = sys.argv[1], int(sys.argv[2])
os.makedirs(folder, exist_ok=True)
ca, key, cert = (os.path.join(folder, n) for n in ("ca.pem", "server.key", "server.pem"))
if not os.path.exists(cert):
    run = lambda *a: subprocess.run(a, check=True, capture_output=True)
    run("openssl", "req", "-x509", "-newkey", "rsa:2048", "-nodes", "-keyout", os.path.join(folder, "ca.key"), "-out", ca,
        "-days", "30", "-subj", "/CN=Zirah Mail stand-in authority")
    run("openssl", "req", "-newkey", "rsa:2048", "-nodes", "-keyout", key, "-out", os.path.join(folder, "server.csr"),
        "-subj", "/CN=localhost")
    with open(os.path.join(folder, "server.ext"), "w") as f:
        f.write("basicConstraints=CA:FALSE\nextendedKeyUsage=serverAuth\nsubjectAltName=DNS:localhost\n")
    run("openssl", "x509", "-req", "-in", os.path.join(folder, "server.csr"), "-CA", ca, "-CAkey", os.path.join(folder, "ca.key"),
        "-CAcreateserial", "-out", cert, "-days", "30", "-extfile", os.path.join(folder, "server.ext"))
with open(os.path.join(folder, "bundle.pem"), "w") as out:
    out.write(open("/etc/ssl/certs/ca-certificates.crt").read() + "\n" + open(ca).read())

context = ssl.create_default_context(ssl.Purpose.CLIENT_AUTH)
context.load_cert_chain(cert, key)
tries = {}
lock = threading.Lock()


class Imap(socketserver.StreamRequestHandler):
    def handle(self):
        try:
            self.talk()
        except (BrokenPipeError, ConnectionResetError, ssl.SSLError):
            pass   # Mail hangs up after LOGOUT without waiting for the answer

    def talk(self):
        conn = context.wrap_socket(self.request, server_side=True)
        f = conn.makefile("rwb", buffering=0)
        say = lambda line: f.write(line.encode() + b"\r\n")
        say("* OK [CAPABILITY IMAP4rev1 AUTH=XOAUTH2 SASL-IR LOGINDISABLED UIDPLUS MOVE] The Microsoft Exchange IMAP4 service is ready.")
        signed_in = False
        while True:
            line = f.readline()
            if not line:
                return
            words = line.decode().rstrip("\r\n").split(" ")
            tag, command = words[0], (words[1].upper() if len(words) > 1 else "")
            if command == "AUTHENTICATE" and not signed_in:
                say("+ ")
                answer = base64.b64decode(f.readline().strip()).decode()
                fields = dict(p.split("=", 1) for p in answer.split("\x01") if "=" in p)
                user = fields.get("user", "")
                name = user.split("@")[0]
                with lock:
                    tries[user] = tries.get(user, 0) + 1
                    n = tries[user]
                print("stand-in: try", n, "of", user, file=sys.stderr, flush=True)
                if fields.get("auth") != "Bearer good-token" or name == "bad":
                    say(tag + " NO AUTHENTICATE failed.")
                elif name == "open" or (name == "flaky" and n % 2 == 0):
                    signed_in = True
                    say(tag + " OK AUTHENTICATE completed.")
                else:
                    say(tag + " NO User is authenticated but not connected.")
            elif not signed_in:
                say(tag + " BAD Command received in Invalid state.")
            elif command == "CAPABILITY":
                say("* CAPABILITY IMAP4rev1 UIDPLUS MOVE")
                say(tag + " OK CAPABILITY completed.")
            elif command in ("LIST", "LSUB"):
                if len(words) > 3 and words[3] == '""':
                    say('* LIST (\\Noselect \\HasChildren) "/" ""')
                else:
                    say('* LIST (\\HasNoChildren) "/" INBOX')
                    say('* LIST (\\HasNoChildren \\Sent) "/" "Sent Items"')
                say(tag + " OK LIST completed.")
            elif command == "LOGOUT":
                say("* BYE Microsoft Exchange Server IMAP4 server signing off.")
                say(tag + " OK LOGOUT completed.")
                return
            else:
                say(tag + " OK " + command + " completed.")


class Server(socketserver.ThreadingTCPServer):
    allow_reuse_address = True
    daemon_threads = True


print("stand-in Outlook IMAP on localhost:%d" % port, file=sys.stderr, flush=True)
Server(("127.0.0.1", port), Imap).serve_forever()
