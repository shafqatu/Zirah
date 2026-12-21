#!/usr/bin/env python3
"""A pretend Google Cast device for testing zirah-cast without a TV.

Speaks CASTV2 (TLS, length-prefixed protobuf CastMessages) like a
Chromecast: answers the genuine-device check with a certificate chain made up
here (so the real check must say "not proven", and the tests' own check with
this script's test root must say "genuine"), runs a pretend Default Media
Receiver, and on LOAD fetches the URL it was given the way a TV would,
reporting what came back.

    fakecast.py [--port 8009] [--dir DIR] [--bad-signature] [--long-tls] [--silent-auth]

Writes into DIR: test-root.pem (the made-up root), and after each check
last-reply.bin, last-nonce.bin, last-peer.der for zirah-cast-tests.
Each event is printed as one JSON line.
"""
import argparse, json, os, socket, ssl, struct, subprocess, sys, tempfile, threading, time, urllib.parse, urllib.request


def log(**kw):
    kw['t'] = round(time.time(), 3)
    print(json.dumps(kw), flush=True)


# ---- protobuf, by hand (cast_channel.proto)
def varint(n):
    out = bytearray()
    while n >= 0x80:
        out.append((n & 0x7F) | 0x80)
        n >>= 7
    out.append(n)
    return bytes(out)


def field_varint(num, v):
    return varint(num << 3) + varint(v)


def field_bytes(num, b):
    return varint(num << 3 | 2) + varint(len(b)) + b


def parse(buf):
    i, out = 0, []
    while i < len(buf):
        k, i = read_varint(buf, i)
        num, wt = k >> 3, k & 7
        if wt == 0:
            v, i = read_varint(buf, i)
        elif wt == 2:
            n, i = read_varint(buf, i)
            v, i = buf[i:i + n], i + n
        else:
            raise ValueError('wire type %d' % wt)
        out.append((num, v))
    return out


def read_varint(buf, i):
    v = shift = 0
    while True:
        c = buf[i]
        i += 1
        v |= (c & 0x7F) << shift
        if not c & 0x80:
            return v, i
        shift += 7


def cast_message(src, dst, ns, payload, binary=False):
    m = field_varint(1, 0) + field_bytes(2, src.encode()) + field_bytes(3, dst.encode()) + field_bytes(4, ns.encode())
    m += field_varint(5, 1 if binary else 0)
    m += field_bytes(7 if binary else 6, payload if binary else payload.encode())
    return struct.pack('>I', len(m)) + m


# ---- the made-up certificates
def openssl(*args, cwd):
    subprocess.run(['openssl', *args], cwd=cwd, check=True, capture_output=True)


def make_pki(d, long_tls):
    conf = os.path.join(d, 'ca.cnf')
    with open(conf, 'w') as f:
        f.write('[ca]\nbasicConstraints=critical,CA:TRUE\nkeyUsage=critical,keyCertSign,cRLSign\n'
                '[leaf]\nbasicConstraints=critical,CA:FALSE\nkeyUsage=critical,digitalSignature\n')
    openssl('req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'root.key', '-out', 'test-root.pem', '-days', '30',
            '-subj', '/O=Zirah test/CN=Not a Cast Root', '-addext', 'basicConstraints=critical,CA:TRUE', cwd=d)
    openssl('req', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'ica.key', '-out', 'ica.csr', '-subj', '/O=Zirah test/CN=Test ICA', cwd=d)
    openssl('x509', '-req', '-in', 'ica.csr', '-CA', 'test-root.pem', '-CAkey', 'root.key', '-CAcreateserial', '-out', 'ica.pem',
            '-days', '30', '-extfile', 'ca.cnf', '-extensions', 'ca', cwd=d)
    openssl('req', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'device.key', '-out', 'device.csr', '-subj', '/O=Zirah test/CN=FakeCast device', cwd=d)
    openssl('x509', '-req', '-in', 'device.csr', '-CA', 'ica.pem', '-CAkey', 'ica.key', '-CAcreateserial', '-out', 'device.pem',
            '-days', '30', '-extfile', 'ca.cnf', '-extensions', 'leaf', cwd=d)
    # The TLS certificate a Cast device makes for the day: self-signed, short
    openssl('req', '-x509', '-newkey', 'rsa:2048', '-nodes', '-keyout', 'tls.key', '-out', 'tls.pem', '-days', '30' if long_tls else '2',
            '-subj', '/CN=fakecast', cwd=d)
    for name in ('ica', 'device', 'tls'):
        openssl('x509', '-in', name + '.pem', '-outform', 'DER', '-out', name + '.der', cwd=d)


class Device:
    def __init__(self, conn, args, d):
        self.conn, self.args, self.d = conn, args, d
        self.lock = threading.Lock()
        self.apps = []
        self.volume = {'level': 0.4, 'muted': False}
        self.media = None
        self.alive = True

    def send(self, src, dst, ns, obj=None, binary=None):
        data = cast_message(src, dst, ns, binary if binary is not None else json.dumps(obj), binary is not None)
        with self.lock:
            try:
                self.conn.sendall(data)
            except OSError:
                self.alive = False

    def receiver_status(self, rid=0):
        return {'type': 'RECEIVER_STATUS', 'requestId': rid, 'status': {'applications': self.apps, 'volume': self.volume}}

    def media_status(self, rid=0, state='PLAYING', idle=None):
        st = {'mediaSessionId': 1, 'playerState': state, 'currentTime': self.media.get('time', 0) if self.media else 0,
              'volume': {'level': 1, 'muted': False}, 'media': self.media.get('info', {}) if self.media else {}}
        if idle:
            st['idleReason'] = idle
        return {'type': 'MEDIA_STATUS', 'requestId': rid, 'status': [st]}

    def run(self):
        buf = b''
        threading.Thread(target=self.pinger, daemon=True).start()
        while self.alive:
            try:
                chunk = self.conn.recv(65536)
            except OSError:
                break
            if not chunk:
                break
            buf += chunk
            while len(buf) >= 4:
                n = struct.unpack('>I', buf[:4])[0]
                if len(buf) < 4 + n:
                    break
                frame, buf = buf[4:4 + n], buf[4 + n:]
                self.on_frame(frame)
        self.alive = False
        log(event='disconnected')

    def pinger(self):
        while self.alive:
            time.sleep(5)
            self.send('receiver-0', '*', 'urn:x-cast:com.google.cast.tp.heartbeat', {'type': 'PING'})

    def on_frame(self, frame):
        f = dict(parse(frame))
        src, dst, ns = f[2].decode(), f[3].decode(), f[4].decode()
        if f.get(5) == 1:
            self.on_auth(src, f[7])
            return
        msg = json.loads(f[6].decode())
        t = msg.get('type')
        rid = msg.get('requestId', 0)
        if ns.endswith('heartbeat'):
            if t == 'PING':
                self.send(dst, src, ns, {'type': 'PONG'})
            return
        log(event='message', ns=ns.rsplit('.', 1)[-1], to=dst, type=t, body={k: v for k, v in msg.items() if k not in ('type', 'requestId', 'senderInfo')})
        if ns.endswith('tp.connection'):
            return
        if ns.endswith('receiver'):
            if t == 'GET_STATUS':
                self.send('receiver-0', src, ns, self.receiver_status(rid))
            elif t == 'LAUNCH':
                self.apps = [{'appId': msg['appId'], 'displayName': 'Default Media Receiver', 'sessionId': 'sess-1', 'transportId': 'web-5',
                              'namespaces': [{'name': 'urn:x-cast:com.google.cast.media'}], 'isIdleScreen': False}]
                self.send('receiver-0', src, ns, self.receiver_status(rid))
            elif t == 'STOP':
                self.apps = []
                self.send('receiver-0', src, ns, self.receiver_status(rid))
            elif t == 'SET_VOLUME':
                self.volume.update(msg.get('volume', {}))
                self.send('receiver-0', src, ns, self.receiver_status(rid))
            return
        if ns.endswith('media'):
            if t == 'LOAD':
                info = msg['media']
                self.media = {'info': info, 'time': msg.get('currentTime', 0)}
                threading.Thread(target=self.fetch, args=(info,), daemon=True).start()
                self.send('web-5', src, ns, self.media_status(rid, 'BUFFERING'))
                self.send('web-5', '*', ns, self.media_status(0, 'PLAYING' if msg.get('autoplay', True) else 'PAUSED'))
            elif t in ('PLAY', 'PAUSE'):
                self.send('web-5', src, ns, self.media_status(rid, 'PLAYING' if t == 'PLAY' else 'PAUSED'))
            elif t == 'SEEK':
                if self.media:
                    self.media['time'] = msg.get('currentTime', 0)
                self.send('web-5', src, ns, self.media_status(rid))
            elif t == 'GET_STATUS':
                self.send('web-5', src, ns, self.media_status(rid))
            elif t == 'STOP':
                self.send('web-5', src, ns, self.media_status(rid, 'IDLE', 'CANCELLED'))

    def fetch(self, info):
        """What the TV does after LOAD: fetch the picture (and the subtitles) from the sender."""
        url = info['contentId']
        if self.args.fetch_host:
            u = urllib.parse.urlsplit(url)
            url = u._replace(netloc='%s:%d' % (self.args.fetch_host, u.port)).geturl()
            log(event='fetch-via', url=url)
        until = time.time() + self.args.retry
        while True:
            try:
                urllib.request.urlopen(urllib.request.Request(url, method='HEAD'), timeout=3).close()
                break
            except Exception as e:
                if time.time() > until:
                    break
                time.sleep(1)
        saved = open(self.args.save, 'wb') if self.args.save else None
        try:
            req = urllib.request.Request(url, headers={'Range': 'bytes=0-'})
            with urllib.request.urlopen(req, timeout=10) as r:
                start = time.time()
                got, head = 0, b''
                while time.time() - start < float(self.args.read_seconds):
                    b = r.read(65536)
                    if not b:
                        break
                    if len(head) < 16:
                        head += b[:16 - len(head)]
                    got += len(b)
                    if saved:
                        saved.write(b)
                log(event='fetched', url=url.split('/')[-1], status=r.status, type=r.headers.get('Content-Type'),
                    length=r.headers.get('Content-Length'), ranges=r.headers.get('Accept-Ranges'), bytes=got, head=head[4:8].decode('latin1'))
        except Exception as e:
            log(event='fetch-failed', url=url, error=str(e))
        for tr in info.get('tracks', []):
            try:
                with urllib.request.urlopen(tr['trackContentId'], timeout=10) as r:
                    text = r.read().decode('utf-8', 'replace')
                    log(event='fetched-track', type=r.headers.get('Content-Type'), cors=r.headers.get('Access-Control-Allow-Origin'),
                        cues=text.count('-->'), first=text.split('\n\n')[1][:80] if '\n\n' in text else text[:80])
            except Exception as e:
                log(event='track-failed', error=str(e))

    def on_auth(self, src, payload):
        msg = dict(parse(payload))
        ch = dict(parse(msg[1]))
        nonce = ch.get(2, b'')
        with open(os.path.join(self.d, 'last-nonce.bin'), 'wb') as f:
            f.write(nonce)
        log(event='auth-challenge', nonce=len(nonce), hash='sha256' if ch.get(3) == 1 else 'sha1')
        if self.args.silent_auth:
            return
        tls_der = open(os.path.join(self.d, 'tls.der'), 'rb').read()
        data = nonce + tls_der
        if self.args.bad_signature:
            data = b'x' + data
        sig = subprocess.run(['openssl', 'dgst', '-sha256', '-sign', os.path.join(self.d, 'device.key')], input=data, capture_output=True, check=True).stdout
        resp = field_bytes(1, sig) + field_bytes(2, open(os.path.join(self.d, 'device.der'), 'rb').read())
        resp += field_bytes(3, open(os.path.join(self.d, 'ica.der'), 'rb').read())
        resp += field_varint(4, 1) + field_bytes(5, nonce) + field_varint(6, 1)
        reply = field_bytes(2, resp)
        with open(os.path.join(self.d, 'last-reply.bin'), 'wb') as f:
            f.write(reply)
        with open(os.path.join(self.d, 'last-peer.der'), 'wb') as f:
            f.write(tls_der)
        self.send('receiver-0', src, 'urn:x-cast:com.google.cast.tp.deviceauth', binary=reply)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--port', type=int, default=8009)
    ap.add_argument('--bind', default='127.0.0.1')
    ap.add_argument('--dir')
    ap.add_argument('--bad-signature', action='store_true')
    ap.add_argument('--long-tls', action='store_true')
    ap.add_argument('--silent-auth', action='store_true')
    ap.add_argument('--read-seconds', default='3')
    ap.add_argument('--fetch-host', help='fetch from this host instead of the URL\'s (through a forward)')
    ap.add_argument('--retry', type=float, default=0, help='keep trying to fetch for this many seconds')
    ap.add_argument('--save', help='save what was fetched here')
    args = ap.parse_args()
    d = args.dir or tempfile.mkdtemp(prefix='fakecast-')
    os.makedirs(d, exist_ok=True)
    make_pki(d, args.long_tls)
    ctx = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
    ctx.load_cert_chain(os.path.join(d, 'tls.pem'), os.path.join(d, 'tls.key'))
    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind((args.bind, args.port))
    srv.listen(4)
    log(event='listening', port=args.port, dir=d)
    while True:
        raw, addr = srv.accept()
        try:
            conn = ctx.wrap_socket(raw, server_side=True)
        except ssl.SSLError as e:
            log(event='tls-failed', error=str(e))
            continue
        log(event='connected', peer=addr[0])
        threading.Thread(target=Device(conn, args, d).run, daemon=True).start()


if __name__ == '__main__':
    main()
