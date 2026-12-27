#!/usr/bin/env python3
"""Does a Wayland app that starts now get the keyboard's keymap?

A bare client on the wire protocol (no libraries): binds wl_seat, asks for a
wl_keyboard, does two roundtrips and prints the keymap event (format 1 =
xkb, 0 = "no keymap") or "NO KEYMAP" when none came. Chromium before 158 and
the Electron apps on it crash when they get no keymap (docs/design.md, "The
seat is never left without a keyboard"). With --watch SECONDS it asks again
every half second and prints a line, with the time, whenever the answer
changes.

Run it in the session as the person, on a test machine:
  python3 -I keymap-probe.py [--watch 600]
(XDG_RUNTIME_DIR set; WAYLAND_DISPLAY, if not set, is wayland-1)
"""
import array, os, socket, struct, sys, time


def frame(obj, op, payload=b''):
    return struct.pack('<II', obj, ((8 + len(payload)) << 16) | op) + payload


def wstr(s):
    b = s.encode() + b'\0'
    return struct.pack('<I', len(b)) + b + b'\0' * ((4 - len(b) % 4) % 4)


def probe():
    path = os.path.join(os.environ['XDG_RUNTIME_DIR'], os.environ.get('WAYLAND_DISPLAY', 'wayland-1'))
    s = socket.socket(socket.AF_UNIX)
    s.connect(path)
    s.settimeout(3)
    buf, fds = b'', []

    def read_events(until_cb):
        nonlocal buf
        evs = []
        while True:
            while len(buf) >= 8:
                obj, so = struct.unpack('<II', buf[:8])
                size, op = so >> 16, so & 0xffff
                if len(buf) < size:
                    break
                evs.append((obj, op, buf[8:size]))
                buf = buf[size:]
                if obj == until_cb and op == 0:
                    return evs
            data, anc, _, _ = s.recvmsg(65536, socket.CMSG_LEN(16 * 4))
            if not data:
                raise EOFError
            for lvl, typ, d in anc:
                if lvl == socket.SOL_SOCKET and typ == socket.SCM_RIGHTS:
                    a = array.array('i'); a.frombytes(d[:len(d) - len(d) % 4]); fds.extend(a)
            buf += data

    s.sendall(frame(1, 1, struct.pack('<I', 2)) + frame(1, 0, struct.pack('<I', 3)))
    seat_name = None
    for obj, op, p in read_events(3):
        if obj == 2 and op == 0:
            name, = struct.unpack('<I', p[:4]); ln, = struct.unpack('<I', p[4:8])
            iface = p[8:8 + ln - 1].decode()
            if iface == 'wl_seat' and seat_name is None:
                seat_name = name
    if seat_name is None:
        return 'no wl_seat'
    s.sendall(frame(2, 0, struct.pack('<I', seat_name) + wstr('wl_seat') + struct.pack('<II', 5, 4))
              + frame(4, 1, struct.pack('<I', 5)) + frame(1, 0, struct.pack('<I', 6)))
    evs = read_events(6)
    s.sendall(frame(1, 0, struct.pack('<I', 7)))
    evs += read_events(7)
    caps, keymap = None, None
    fdi = 0
    for obj, op, p in evs:
        if obj == 4 and op == 0:
            caps, = struct.unpack('<I', p[:4])
        if obj == 5 and op == 0:
            fmt, size = struct.unpack('<II', p[:8])
            keymap = (fmt, size)
    for f in fds:
        os.close(f)
    s.close()
    k = 'NO KEYMAP' if keymap is None else ('keymap format=%d size=%d' % keymap)
    return 'caps=%s %s' % (caps, k)


if __name__ == '__main__':
    if len(sys.argv) > 2 and sys.argv[1] == '--watch':
        end, last = time.time() + float(sys.argv[2]), None
        while time.time() < end:
            try:
                r = probe()
            except Exception as e:
                r = 'error %r' % e
            if r != last:
                print(time.strftime('%H:%M:%S'), r, flush=True)
                last = r
            time.sleep(0.5)
    else:
        print(probe())
