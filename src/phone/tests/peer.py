#!/usr/bin/env python3
"""A pretend Android phone with KDE Connect (protocol 8), for testing Zirah
Phone without a phone: discovery (UDP), the TCP and TLS handshake both ways
(identity before and inside TLS, targetDeviceId), pairing with the
timestamp and the key both screens show, packets, and payloads (the phone
serves them on a port of 1739–1764 and the receiver connects as TLS client).

    from peer import Phone
    p = Phone(home="/tmp/phone-a")      # keeps its key there, as a phone does
    p.listen()                          # TCP server; p.announce(host) says who it is on UDP
    p.connect(host, 1716, target_id)    # or connects in itself

Run alone: peer.py announce HOST   (a phone that answers like Android's app)
"""
import datetime
import hashlib
import json
import os
import queue
import socket
import ssl
import sys
import threading
import time
import uuid

import base64
import subprocess

try:
    from cryptography import x509
    from cryptography.hazmat.primitives import hashes, serialization
    from cryptography.hazmat.primitives.asymmetric import ec
    from cryptography.x509.oid import NameOID
    HAVE_CRYPTOGRAPHY = True
except ImportError:   # (on a Mac without it: the openssl command does the same)
    HAVE_CRYPTOGRAPHY = False

CAPS_IN = ["kdeconnect.ping", "kdeconnect.notification.request", "kdeconnect.notification.reply", "kdeconnect.notification.action",
           "kdeconnect.sms.request", "kdeconnect.sms.request_conversations", "kdeconnect.sms.request_conversation",
           "kdeconnect.sms.request_attachment", "kdeconnect.telephony.request_mute", "kdeconnect.clipboard", "kdeconnect.clipboard.connect",
           "kdeconnect.mpris.request", "kdeconnect.findmyphone.request", "kdeconnect.contacts.request_all_uids_timestamps",
           "kdeconnect.contacts.request_vcards_by_uid", "kdeconnect.connectivity_report.request", "kdeconnect.share.request"]
CAPS_OUT = ["kdeconnect.ping", "kdeconnect.battery", "kdeconnect.notification", "kdeconnect.sms.messages", "kdeconnect.sms.attachment_file",
            "kdeconnect.telephony", "kdeconnect.clipboard", "kdeconnect.clipboard.connect", "kdeconnect.mpris", "kdeconnect.share.request",
            "kdeconnect.contacts.response_uids_timestamps", "kdeconnect.contacts.response_vcards", "kdeconnect.connectivity_report"]


def line(t, body, **extra):
    o = {"id": int(time.time() * 1000), "type": t, "body": body}
    o.update(extra)
    return (json.dumps(o, separators=(",", ":")) + "\n").encode()


def spki(cert_der):
    if HAVE_CRYPTOGRAPHY:
        return x509.load_der_x509_certificate(cert_der).public_key().public_bytes(serialization.Encoding.DER, serialization.PublicFormat.SubjectPublicKeyInfo)
    pem = subprocess.run(["openssl", "x509", "-inform", "DER", "-pubkey", "-noout"], input=cert_der, capture_output=True, check=True).stdout.decode()
    return base64.b64decode("".join(l for l in pem.splitlines() if l and not l.startswith("-----")))


def verification_key(cert_a_der, cert_b_der, timestamp):
    a, b = spki(cert_a_der), spki(cert_b_der)
    if a < b:
        a, b = b, a
    return hashlib.sha256(a + b + str(timestamp).encode()).hexdigest()[:8].upper()


class Phone:
    def __init__(self, home="/tmp/zirah-phone-peer", name="Alex’s phone", device_id=None, new_key=False):
        os.makedirs(home, exist_ok=True)
        self.home, self.name = home, name
        idf = os.path.join(home, "id")
        if device_id is None and os.path.exists(idf):
            device_id = open(idf).read().strip()
        self.id = device_id or uuid.uuid4().hex
        open(idf, "w").write(self.id)
        self.key_path, self.cert_path = os.path.join(home, "key.pem"), os.path.join(home, "cert.pem")
        if (new_key or not os.path.exists(self.cert_path)) and not HAVE_CRYPTOGRAPHY:
            subprocess.run(["openssl", "ecparam", "-name", "prime256v1", "-genkey", "-noout", "-out", self.key_path], check=True)
            subprocess.run(["openssl", "req", "-new", "-x509", "-key", self.key_path, "-out", self.cert_path, "-days", "3650",
                            "-subj", "/CN=%s/O=KDE/OU=KDE Connect" % self.id], check=True, capture_output=True)
        elif new_key or not os.path.exists(self.cert_path):
            key = ec.generate_private_key(ec.SECP256R1())
            name_ = x509.Name([x509.NameAttribute(NameOID.COMMON_NAME, self.id), x509.NameAttribute(NameOID.ORGANIZATION_NAME, "KDE"),
                               x509.NameAttribute(NameOID.ORGANIZATIONAL_UNIT_NAME, "KDE Connect")])
            now = datetime.datetime.now(datetime.timezone.utc)
            cert = (x509.CertificateBuilder().subject_name(name_).issuer_name(name_).public_key(key.public_key()).serial_number(x509.random_serial_number())
                    .not_valid_before(now - datetime.timedelta(days=365)).not_valid_after(now + datetime.timedelta(days=3650)).sign(key, hashes.SHA256()))
            open(self.key_path, "wb").write(key.private_bytes(serialization.Encoding.PEM, serialization.PrivateFormat.PKCS8, serialization.NoEncryption()))
            open(self.cert_path, "wb").write(cert.public_bytes(serialization.Encoding.PEM))
        self.cert_der = ssl.PEM_cert_to_DER_cert(open(self.cert_path).read())
        self.sock = None
        self.peer_cert = None
        self.peer_identity = None
        self.packets = queue.Queue()
        self.server = None
        self.tcp_port = None
        self.closed = threading.Event()
        self.lock = threading.Lock()
        self.payloads = {}   # name → bytes, served on request

    # ---- identity ----
    def identity(self, **extra):
        b = {"deviceId": self.id, "deviceName": self.name, "protocolVersion": 8}
        b.update(extra)
        return b

    def full_identity(self):
        return self.identity(deviceType="phone", incomingCapabilities=CAPS_IN, outgoingCapabilities=CAPS_OUT)

    # ---- TLS contexts ----
    def client_ctx(self):
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_CLIENT)
        c.check_hostname = False
        c.verify_mode = ssl.CERT_NONE
        c.load_cert_chain(self.cert_path, self.key_path)
        return c

    def server_ctx(self, other_cert_pem=None):
        c = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        c.load_cert_chain(self.cert_path, self.key_path)
        if other_cert_pem:
            # Ask for Zirah's certificate and check it's the one it says (self-signed)
            c.verify_mode = ssl.CERT_REQUIRED
            c.load_verify_locations(cadata=other_cert_pem)
        return c

    # ---- the phone hears Zirah (we're the TCP server, TLS client) ----
    def listen(self):
        self.server = socket.socket()
        self.server.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        for port in range(1730, 1765):
            try:
                self.server.bind(("0.0.0.0", port))
                break
            except OSError:
                continue
        self.server.listen(4)
        self.tcp_port = self.server.getsockname()[1]
        threading.Thread(target=self._accept, daemon=True).start()

    def _accept(self):
        while True:
            try:
                s, addr = self.server.accept()
            except OSError:
                return
            threading.Thread(target=self._incoming, args=(s,), daemon=True).start()

    def _incoming(self, s):
        f = s.makefile("rb")
        first = json.loads(f.readline())
        self.pre_identity = first["body"]
        tls = self.client_ctx().wrap_socket(s, server_side=False)
        self._after_tls(tls)

    def announce(self, host="127.0.0.1"):
        u = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
        u.setsockopt(socket.SOL_SOCKET, socket.SO_BROADCAST, 1)
        u.sendto(line("kdeconnect.identity", self.identity(tcpPort=self.tcp_port)), (host, 1716))
        u.close()

    # ---- the phone connects to Zirah (TCP client, TLS server) ----
    def connect(self, host, port, target_id, zirah_cert_pem=None):
        s = socket.create_connection((host, port), timeout=5)
        s.sendall(line("kdeconnect.identity", self.identity(targetDeviceId=target_id, targetProtocolVersion=8)))
        tls = self.server_ctx(zirah_cert_pem).wrap_socket(s, server_side=True)
        self._after_tls(tls)

    def _after_tls(self, tls):
        tls.settimeout(None)
        self.peer_cert = tls.getpeercert(binary_form=True)
        tls.sendall(line("kdeconnect.identity", self.full_identity()))
        r = tls.makefile("rb")
        ident = json.loads(r.readline())
        self.peer_identity = ident["body"]
        self.sock = tls
        self.closed.clear()
        threading.Thread(target=self._read, args=(r,), daemon=True).start()

    def _read(self, r):
        try:
            for raw in r:
                self.packets.put(json.loads(raw))
        except (OSError, ValueError):
            pass
        self.closed.set()

    def send(self, t, body=None, **extra):
        with self.lock:
            self.sock.sendall(line(t, body or {}, **extra))

    def expect(self, t, timeout=5, where=None):
        """The next packet of type t (others are kept aside)."""
        end = time.time() + timeout
        kept = []
        try:
            while time.time() < end:
                try:
                    p = self.packets.get(timeout=max(0.05, end - time.time()))
                except queue.Empty:
                    break
                if p["type"] == t and (where is None or where(p["body"])):
                    return p
                kept.append(p)
        finally:
            for p in kept:
                self.packets.put(p)
        return None

    def drain(self):
        out = []
        while not self.packets.empty():
            out.append(self.packets.get())
        return out

    def close(self):
        try:
            self.sock.close()
        except Exception:
            pass

    # ---- payloads: served on a port of 1739–1764 for one TLS connection ----
    def send_with_payload(self, t, body, data, zirah_cert_pem):
        srv = socket.socket()
        srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
        for port in range(1739, 1765):
            try:
                srv.bind(("0.0.0.0", port))
                break
            except OSError:
                continue
        srv.listen(1)
        port = srv.getsockname()[1]
        result = {}

        def serve():
            srv.settimeout(10)
            try:
                s, _ = srv.accept()
                tls = self.server_ctx(zirah_cert_pem).wrap_socket(s, server_side=True)
                result["client_cert"] = tls.getpeercert(binary_form=True)
                tls.sendall(data)
                tls.close()
                result["ok"] = True
            except Exception as e:  # noqa: BLE001 (a test's report)
                result["error"] = str(e)
            srv.close()

        th = threading.Thread(target=serve, daemon=True)
        th.start()
        self.send(t, body, payloadSize=len(data), payloadTransferInfo={"port": port})
        return th, result


if __name__ == "__main__":
    if len(sys.argv) >= 3 and sys.argv[1] == "announce":
        p = Phone(home=os.environ.get("PHONE_HOME", "/tmp/zirah-phone-peer"))
        p.listen()
        p.announce(sys.argv[2])
        print("announced", p.id, "port", p.tcp_port)
        time.sleep(30)
