#!/usr/bin/env python3
"""A pretend network Miracast display (MS-MICE) for testing zirah-cast.

Listens on --mice-port (7250 on a real display) for SOURCE_READY, then calls
the source's RTSP server back and plays the sink's part of WFD: answers M1,
sends M2, offers its formats in M3, takes M4 and M5, sends SETUP (M6) and
PLAY (M7), receives the picture as MPEG-TS over RTP, answers keep-alives,
and after --seconds sends TEARDOWN (M8). The TS it received is saved to
--out and described with ffprobe. Each event is one JSON line.

    fakesink.py [--mice-port 17250] [--rtp-port 19000] [--seconds 6] [--out sink.ts] [--no-aac] [--720]
"""
import argparse, json, socket, struct, subprocess, threading, time


def log(**kw):
    kw['t'] = round(time.time(), 3)
    print(json.dumps(kw), flush=True)


def read_rtsp(sock, buf):
    while b'\r\n\r\n' not in buf:
        d = sock.recv(65536)
        if not d:
            raise EOFError('closed')
        buf += d
    head, rest = buf.split(b'\r\n\r\n', 1)
    length = 0
    for line in head.split(b'\r\n'):
        if line.lower().startswith(b'content-length:'):
            length = int(line.split(b':', 1)[1])
    while len(rest) < length:
        d = sock.recv(65536)
        if not d:
            raise EOFError('closed')
        rest += d
    return head.decode(), rest[:length].decode(), rest[length:]


def header(head, name):
    for line in head.split('\r\n'):
        if line.lower().startswith(name.lower() + ':'):
            return line.split(':', 1)[1].strip()
    return ''


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('--mice-port', type=int, default=17250)
    ap.add_argument('--rtp-port', type=int, default=19000)
    ap.add_argument('--seconds', type=float, default=6)
    ap.add_argument('--out', default='sink.ts')
    ap.add_argument('--no-aac', action='store_true')
    ap.add_argument('--720', dest='only720', action='store_true')
    args = ap.parse_args()

    srv = socket.socket()
    srv.setsockopt(socket.SOL_SOCKET, socket.SO_REUSEADDR, 1)
    srv.bind(('127.0.0.1', args.mice_port))
    srv.listen(1)
    log(event='listening', port=args.mice_port)
    mice, addr = srv.accept()
    data = mice.recv(4096)
    size, version, cmd = struct.unpack('>HBB', data[:4])
    tlvs, i = {}, 4
    while i + 3 <= size:
        t, n = data[i], struct.unpack('>H', data[i + 1:i + 3])[0]
        tlvs[t] = data[i + 3:i + 3 + n]
        i += 3 + n
    name = tlvs.get(0, b'').decode('utf-16-le')
    rtsp_port = struct.unpack('>H', tlvs[2])[0] if 2 in tlvs else 7236
    log(event='mice', command=cmd, version=version, name=name, rtsp_port=rtsp_port, source_id=len(tlvs.get(3, b'')))

    udp = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    udp.bind(('127.0.0.1', args.rtp_port))
    udp.settimeout(0.5)

    s = socket.create_connection((addr[0], rtsp_port), timeout=10)
    buf = b''
    cseq = 1
    session = ''
    cea = '00000020' if args.only720 else '000000a0'   # 720p30 (+ 1080p30)
    caps = ('wfd_video_formats: 00 00 01 08 %s 00000000 00000000 00 0000 0000 00 none none\r\n' % cea +
            ('wfd_audio_codecs: LPCM 00000002 00\r\n' if args.no_aac else 'wfd_audio_codecs: LPCM 00000002 00, AAC 00000001 00\r\n') +
            'wfd_client_rtp_ports: RTP/AVP/UDP;unicast %d 0 mode=play\r\nwfd_content_protection: none\r\n' % args.rtp_port)

    def reply(c, extra='', body=''):
        s.sendall(('RTSP/1.0 200 OK\r\nCSeq: %s\r\n%s\r\n%s' % (c, extra, body)).encode())

    def request(method, url, hdrs=''):
        nonlocal cseq
        s.sendall(('%s %s RTSP/1.0\r\nCSeq: %d\r\n%s\r\n' % (method, url, cseq, hdrs)).encode())
        cseq += 1

    got_ts = bytearray()
    packets = bad = 0
    setup_sent = False
    deadline = None
    s.settimeout(0.3)
    while True:
        try:
            head, body, buf = read_rtsp(s, buf)
        except socket.timeout:
            head = None
        except EOFError:
            log(event='source-closed')
            break
        if head:
            first = head.split('\r\n')[0]
            c = header(head, 'CSeq')
            if first.startswith('RTSP/1.0'):
                log(event='answer', status=first, session=header(head, 'Session'), transport=header(head, 'Transport'))
                if header(head, 'Session'):
                    session = header(head, 'Session').split(';')[0]
                    if not deadline:
                        request('PLAY', 'rtsp://%s/wfd1.0/streamid=0' % addr[0], 'Session: %s\r\n' % session)
                        deadline = time.time() + args.seconds
            else:
                method = first.split(' ')[0]
                log(event='request', method=method, body=body.strip().replace('\r\n', ' | ')[:300])
                if method == 'OPTIONS':
                    reply(c, 'Public: org.wfa.wfd1.0, GET_PARAMETER, SET_PARAMETER\r\n')
                    request('OPTIONS', '*', 'Require: org.wfa.wfd1.0\r\n')
                elif method == 'GET_PARAMETER' and body.strip():
                    reply(c, 'Content-Type: text/parameters\r\nContent-Length: %d\r\n' % len(caps), caps)
                elif method == 'GET_PARAMETER':
                    reply(c)   # keep-alive
                elif method == 'SET_PARAMETER':
                    reply(c)
                    if 'wfd_trigger_method: SETUP' in body and not setup_sent:
                        setup_sent = True
                        request('SETUP', 'rtsp://%s/wfd1.0/streamid=0' % addr[0], 'Transport: RTP/AVP/UDP;unicast;client_port=%d\r\n' % args.rtp_port)
                    elif 'wfd_trigger_method: TEARDOWN' in body:
                        request('TEARDOWN', 'rtsp://%s/wfd1.0/streamid=0' % addr[0], 'Session: %s\r\n' % session)
        # the picture
        try:
            drain_until = time.time() + 0.05   # a little at a time, so RTSP and the clock get a turn
            while time.time() < drain_until:
                pkt, _ = udp.recvfrom(2048)
                packets += 1
                if pkt[0] != 0x80 or (pkt[1] & 0x7F) != 33 or (len(pkt) - 12) % 188 or pkt[12] != 0x47:
                    bad += 1
                got_ts += pkt[12:]
        except socket.timeout:
            pass
        except BlockingIOError:
            pass
        if deadline and time.time() > deadline:
            log(event='rtp', packets=packets, bad=bad, bytes=len(got_ts))
            request('TEARDOWN', 'rtsp://%s/wfd1.0/streamid=0' % addr[0], 'Session: %s\r\n' % session)
            deadline = time.time() + 1e9
            s.settimeout(5)
            try:
                while True:   # answers still queued (PLAY's), then TEARDOWN's
                    head, body, buf = read_rtsp(s, buf)
                    if header(head, 'CSeq') == str(cseq - 1):
                        log(event='teardown-answer', status=head.split('\r\n')[0])
                        break
            except Exception as e:
                log(event='teardown-failed', error=str(e))
            break
    with open(args.out, 'wb') as f:
        f.write(got_ts)
    probe = subprocess.run(['ffprobe', '-v', 'error', '-show_entries', 'stream=codec_name,profile,width,height,r_frame_rate,sample_rate',
                            '-of', 'compact', args.out], capture_output=True, text=True)
    log(event='probe', result=probe.stdout.strip().replace('\n', ' || '))
    try:
        mice.settimeout(3)
        more = mice.recv(4096)
        if more:
            log(event='mice', command=more[3] if len(more) > 3 else None)
    except Exception:
        pass


if __name__ == '__main__':
    main()
