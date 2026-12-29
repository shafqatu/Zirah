#!/usr/bin/env python3
"""The release's QEMU tests, scripted (docs/design.md, "One command for a
release"): each prints PASS / FAIL / SKIP / KNOWN / NOTE lines (also in
DIR/result.txt), a picture of every page it clicks through (DIR/pics/, never
committed: the recovery key pages are marked INTERNAL), and ends with
"RESULT PASS" or "RESULT FAIL" (exit 0 or 1).

  release-test.py prepare ARCH OLD_IMAGE DIR [--dev] [--addon NAME|none] [--baseurl URL]
      The computer an update test starts from: a copy of the last release's
      image (OLD_IMAGE, e.g. out/release-098/out/arm64-sealed-hardware-release/
      zirah_0.9.8.raw) with Install Zirah's mark, set up through the Welcome
      (Sam Lee, a test password made here), two files in Documents and the
      add-on NAME (default dict-deu; from URL's channel when given), then shut
      down; that state stays as the base of every update test. Runs while the
      new version builds.
  release-test.py update ARCH DIR BASEURL VERSION [--dev] [--addon NAME] [--known-failed UNIT]...
      Starts the prepared computer, points it at BASEURL (a local channel,
      e.g. http://10.0.2.2:8441/arm64/{channel}), waits until VERSION is
      downloaded, restarts into it and checks: the version, the files, the
      add-on, failed units (system and the person's), bad unit links, unit
      files, crashes, open ports, LLMNR, AppArmor's compiled profiles against
      this version's sources, and Zirah Chat (sealed) starting as the dock
      starts it.
  release-test.py fresh ARCH IMAGE DIR VERSION [--dvd] [--dev] [--known-failed UNIT]...
      A copy of IMAGE (the .iso from 0.9.12, a stick image before) as a 16 GB
      USB stick, a blank 40 GB disk: Install Zirah (Erase and install), the
      first start from the disk, the Welcome, the same checks. --dvd: the
      .iso as the machine's DVD instead, read-only (x86-64: on its SATA
      port; arm64: a SCSI CD on virtio-scsi, as virt has no IDE), so Zirah
      starts from a disc and installs from it.
  release-test.py stop DIR
      Ends that test's machine.

A test that passes deletes its disks (--keep-disks keeps them); one that
fails keeps them for a look. ARCH is arm64 or x86-64. --dev: a development image (root on the serial
line, a "dev" account, no Welcome; scripts/release.sh --test). The click
positions come from the 0.9.7 and 0.9.8 pictures (a 1440x900 screen); a page
that doesn't move after its click is clicked once more and then noted, and
the checks over the serial line decide PASS or FAIL. Look at the pictures
when a test fails, or when the pages changed in this version.

QEMU: one machine per call, 4 GB. scripts/release.sh books the slots in
out/qemu-queue.txt; called by hand, book one yourself."""
import hashlib, json, os, re, secrets, shutil, signal, socket, struct, subprocess, sys, tempfile, threading, time

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
CURRENT = []   # the machine running, stopped when this test is stopped


def on_signal(sig, frame):
    for m in CURRENT:
        try:
            m.stop()
        except Exception:
            pass
    sys.exit(128 + sig)

# ---------------------------------------------------------------- results


class Results:
    def __init__(self, d):
        self.path = os.path.join(d, 'result.txt')
        self.failed = 0
        open(self.path, 'a').write('==== %s %s\n' % (time.strftime('%Y-%m-%d %H:%M:%S'), ' '.join(sys.argv[1:])))

    def add(self, kind, name, detail=''):
        line = '%s %s%s' % (kind, name, (': ' + detail) if detail else '')
        if kind == 'FAIL':
            self.failed += 1
        print(time.strftime('%H:%M:%S ') + line, flush=True)
        open(self.path, 'a').write(time.strftime('%H:%M:%S ') + line + '\n')

    def check(self, ok, name, good, bad):
        self.add('PASS' if ok else 'FAIL', name, good if ok else bad)
        return ok

    def end(self):
        self.add('RESULT', 'PASS' if self.failed == 0 else 'FAIL', '%d failed' % self.failed if self.failed else '')
        sys.exit(1 if self.failed else 0)


# ---------------------------------------------------------------- the machine

class Machine:
    """One QEMU machine for DIR: its files in DIR/machine, its sockets in a
    short folder (a Unix socket's path has at most 104 bytes on macOS)."""

    def __init__(self, arch, d, dev):
        self.arch, self.d, self.dev = arch, os.path.abspath(d), dev
        self.m = os.path.join(self.d, 'machine')
        os.makedirs(self.m, exist_ok=True)
        os.makedirs(os.path.join(self.d, 'pics'), exist_ok=True)
        self.run_dir = os.path.join(tempfile.gettempdir(), 'zirah-rt-' + hashlib.sha1(self.d.encode()).hexdigest()[:10])
        os.makedirs(self.run_dir, mode=0o700, exist_ok=True)
        self.qmp_path = os.path.join(self.run_dir, 'qmp')
        self.ser_path = os.path.join(self.run_dir, 'ser')
        self.tpm_sock = os.path.join(self.run_dir, 'tpm')
        self.pid_path = os.path.join(self.m, 'qemu.pid')
        self.log_path = os.path.join(self.m, 'serial.log')
        self.secret_path = os.path.join(self.d, 'secret')
        self.buf = bytearray()
        self.lock = threading.Lock()
        self.sock = None
        self.npic = len(os.listdir(os.path.join(self.d, 'pics')))
        self.size = (1440, 900)
        # waits: an emulated Intel machine is several times slower
        self.slow = 1 if arch == 'arm64' else 4

    # --- the password (letters and digits: QMP types US keys), never printed
    def secret(self):
        if not os.path.exists(self.secret_path):
            a = 'abcdefghijkmnpqrstuvwxyz23456789'
            s = 'Zr' + ''.join(secrets.choice(a) for _ in range(12)) + '7q'
            fd = os.open(self.secret_path, os.O_WRONLY | os.O_CREAT | os.O_EXCL, 0o600)
            os.write(fd, s.encode()); os.close(fd)
        return open(self.secret_path).read().strip()

    def running(self):
        return os.path.exists(self.pid_path) and subprocess.run(['pkill', '-0', '-F', self.pid_path], capture_output=True).returncode == 0

    def start(self, disk, stick=None, dvd=None):
        if self.running():
            raise SystemExit('a machine already runs for ' + self.d)
        fw = subprocess.check_output(['brew', '--prefix', 'qemu'], text=True).strip() + '/share/qemu'
        for f in (self.qmp_path, self.ser_path, self.tpm_sock):
            if os.path.exists(f): os.remove(f)
        vars_ = os.path.join(self.m, 'vars.fd')
        if not os.path.exists(vars_):
            shutil.copy(fw + ('/edk2-arm-vars.fd' if self.arch == 'arm64' else '/edk2-i386-vars.fd'), vars_)
        fmt = lambda f: 'qcow2' if f.endswith('.qcow2') else 'raw'
        # detect-zeroes: blocks of zeros the computer writes (a copied ESP's free room) take no room on the Mac
        common = ['-smp', '4', '-m', '4G', '-device', 'qemu-xhci,id=xhci',
                  '-drive', 'if=none,id=disk,format=%s,file=%s,detect-zeroes=on' % (fmt(disk), disk),
                  '-device', 'virtio-blk-pci,drive=disk,bootindex=%d' % (1 if stick or dvd else 0)]
        if dvd:
            # the .iso as a disc, read-only; -no-reboot: QEMU quits = the disc is out
            common += ['-drive', 'if=none,id=dvd,media=cdrom,readonly=on,format=raw,file=%s' % dvd, '-no-reboot']
            if self.arch == 'arm64':
                common += ['-device', 'virtio-scsi-pci,id=scsi0', '-device', 'scsi-cd,bus=scsi0.0,drive=dvd,bootindex=0']
            else:
                common += ['-device', 'ide-cd,bus=ide.1,drive=dvd,bootindex=0']
        if stick:
            # a USB stick (Install-or-Try comes only from a removable disk); -no-reboot: QEMU quits = the stick is out
            common += ['-drive', 'if=none,id=stick,format=%s,file=%s' % (fmt(stick), stick),
                       '-device', 'usb-storage,bus=xhci.0,drive=stick,bootindex=0,removable=on', '-no-reboot']
        common += ['-netdev', 'user,id=net0', '-device', 'virtio-net-pci,netdev=net0,romfile=',
                   '-device', 'usb-kbd,bus=xhci.0', '-device', 'usb-tablet,bus=xhci.0',
                   '-display', 'none', '-qmp', 'unix:%s,server,nowait' % self.qmp_path,
                   '-serial', 'unix:%s,server,nowait' % self.ser_path, '-pidfile', self.pid_path]
        if self.arch == 'arm64':
            # no TPM: QEMU's tpm-tis-device fails under hvf (the start-up password is asked instead)
            args = ['qemu-system-aarch64', '-machine', 'virt,accel=hvf', '-cpu', 'host',
                    '-drive', 'if=pflash,format=raw,readonly=on,file=%s/edk2-aarch64-code.fd' % fw,
                    '-drive', 'if=pflash,format=raw,file=' + vars_,
                    '-device', 'virtio-gpu-pci,id=gpu0,xres=1440,yres=900'] + common
        else:
            tpm = os.path.join(self.m, 'tpm')
            os.makedirs(tpm, exist_ok=True)
            tpid = os.path.join(tpm, 'swtpm.pid')
            if not (os.path.exists(tpid) and subprocess.run(['pkill', '-0', '-F', tpid], capture_output=True).returncode == 0):
                subprocess.run(['swtpm', 'socket', '--tpmstate', 'dir=' + tpm, '--ctrl', 'type=unixio,path=' + self.tpm_sock,
                                '--tpm2', '--flags', 'startup-clear', '--pid', 'file=' + tpid, '--daemon'], check=True)
                for _ in range(50):
                    if os.path.exists(self.tpm_sock): break
                    time.sleep(0.1)
            args = ['qemu-system-x86_64', '-machine', 'q35', '-accel', 'tcg,thread=multi',
                    # no AVX2: QEMU reads a masked load whole, past the edge Qt masks out (a crash no
                    # real chip has), nor what comes only with it (Qt takes VAES to mean AVX2)
                    '-cpu', 'max,avx2=off,vaes=off,vpclmulqdq=off,gfni=off',
                    '-drive', 'if=pflash,format=raw,readonly=on,file=%s/edk2-x86_64-code.fd' % fw,
                    '-drive', 'if=pflash,format=raw,file=' + vars_,
                    '-chardev', 'socket,id=chrtpm,path=' + self.tpm_sock, '-tpmdev', 'emulator,id=tpm0,chardev=chrtpm',
                    '-device', 'tpm-crb,tpmdev=tpm0',
                    '-device', 'virtio-vga,id=gpu0,xres=1440,yres=900'] + common
        with open(os.path.join(self.m, 'qemu.log'), 'a') as lg:
            lg.write('==== %s %s\n' % (time.strftime('%H:%M:%S'), ' '.join(args)))
        subprocess.Popen(args, stdout=open(os.path.join(self.m, 'qemu.log'), 'a'), stderr=subprocess.STDOUT,
                         stdin=subprocess.DEVNULL, start_new_session=True)
        for _ in range(200):
            if os.path.exists(self.qmp_path) and os.path.exists(self.ser_path): break
            time.sleep(0.1)
        else:
            raise SystemExit('QEMU did not start: ' + os.path.join(self.m, 'qemu.log'))
        self.buf = bytearray()
        self.sock = socket.socket(socket.AF_UNIX)
        self.sock.connect(self.ser_path)
        threading.Thread(target=self._reader, daemon=True).start()
        if self not in CURRENT:
            CURRENT.append(self)

    def _reader(self):
        log = open(self.log_path, 'ab')
        while True:
            try:
                d = self.sock.recv(65536)
            except OSError:
                return
            if not d:
                return
            log.write(d); log.flush()
            with self.lock:
                self.buf += d

    def stop(self):
        try:
            self.qmp({"execute": "quit"})
        except OSError:
            pass
        for _ in range(100):
            if not self.running(): break
            time.sleep(0.3)
        tpid = os.path.join(self.m, 'tpm', 'swtpm.pid')
        if os.path.exists(tpid):
            subprocess.run(['pkill', '-F', tpid], capture_output=True)
        if self.sock:
            self.sock.close(); self.sock = None

    def wait_exit(self, timeout):
        end = time.time() + timeout
        while time.time() < end:
            if not self.running():
                if self.sock: self.sock.close(); self.sock = None
                return True
            time.sleep(1)
        return False

    # --- QMP
    def qmp(self, *cmds):
        s = socket.socket(socket.AF_UNIX)
        s.settimeout(60)
        s.connect(self.qmp_path)
        f = s.makefile('rw')
        f.readline()
        f.write(json.dumps({"execute": "qmp_capabilities"}) + "\n"); f.flush(); f.readline()
        out = []
        for c in cmds:
            if isinstance(c, (int, float)):
                time.sleep(c); continue
            f.write(json.dumps(c) + "\n"); f.flush()
            while True:
                r = json.loads(f.readline())
                if 'return' in r or 'error' in r:
                    out.append(r); break
        s.close()
        return out

    def frame(self):
        """The screen now, as raw rows (PPM), for telling pages apart."""
        p = os.path.join(self.run_dir, 'now.ppm')
        if os.path.exists(p): os.remove(p)
        self.qmp({"execute": "screendump", "arguments": {"filename": p, "format": "ppm", "device": "gpu0"}})
        data = open(p, 'rb').read()
        m = re.match(rb'P6\s+(\d+)\s+(\d+)\s+(\d+)\s', data)
        if not m:
            return None
        w, h = int(m.group(1)), int(m.group(2))
        self.size = (w, h)
        px = data[m.end():]
        return [px[i * w * 3:(i + 1) * w * 3] for i in range(h)]

    @staticmethod
    def rows_differ(a, b, box=None):
        """Rows that differ; with box (x0, y0, x1, y1, on the 1440x900 screen), only within it."""
        if a is None or b is None or len(a) != len(b):
            return 10 ** 6
        if box is None:
            return sum(1 for x, y in zip(a, b) if x != y)
        h, w = len(a), len(a[0]) // 3
        x0, x1 = 3 * (box[0] * w // 1440), 3 * (box[2] * w // 1440)
        return sum(1 for r in range(box[1] * h // 900, min(h, box[3] * h // 900)) if a[r][x0:x1] != b[r][x0:x1])

    def settle(self, timeout, quiet_rows=30):
        """Until the screen stops changing (a blinking caret is allowed)."""
        end = time.time() + timeout
        prev, calm = self.frame(), 0
        while time.time() < end:
            time.sleep(0.8)
            cur = self.frame()
            calm = calm + 1 if self.rows_differ(prev, cur) <= quiet_rows else 0
            if calm >= 2:
                return cur
            prev = cur
        return prev

    def shot(self, name):
        self.npic += 1
        p = os.path.join(self.d, 'pics', '%02d-%s.png' % (self.npic, name))
        self.qmp({"execute": "screendump", "arguments": {"filename": p, "format": "png", "device": "gpu0"}})
        print('PICTURE ' + p, flush=True)
        return p

    # --- input (positions on a 1440x900 screen; another size is scaled)
    def click(self, x, y, button='left'):
        w, h = self.size
        x, y = x * w / 1440, y * h / 900
        ax = lambda v, m: int(v * 32767 / max(1, m - 1))
        move = {"execute": "input-send-event", "arguments": {"events": [
            {"type": "abs", "data": {"axis": "x", "value": ax(x, w)}}, {"type": "abs", "data": {"axis": "y", "value": ax(y, h)}}]}}
        press = lambda down: {"execute": "input-send-event", "arguments": {"events": [{"type": "btn", "data": {"down": down, "button": button}}]}}
        self.qmp(move, 0.15, press(True), 0.08, press(False))

    KEYS = {' ': 'spc', '\n': 'ret', '-': 'minus', '.': 'dot'}

    def type(self, text):
        cmds = []
        for ch in text:
            if ch.isascii() and ch.isalpha():
                ks = (['shift'] if ch.isupper() else []) + [ch.lower()]
            elif ch.isdigit():
                ks = [ch]
            elif ch in self.KEYS:
                ks = [self.KEYS[ch]]
            else:
                raise SystemExit('no key for %r' % ch)
            ev = lambda k, d: {"type": "key", "data": {"down": d, "key": {"type": "qcode", "data": k}}}
            # press and release in one event: a slow guest can't take it for a held key
            cmds += [{"execute": "input-send-event", "arguments": {"events": [ev(k, True) for k in ks] + [ev(k, False) for k in reversed(ks)]}},
                     0.13 * (1 if self.slow == 1 else 2)]
        self.qmp(*cmds)

    def key(self, combo):
        self.qmp({"execute": "send-key", "arguments": {"keys": [{"type": "qcode", "data": k} for k in combo.split('-')], "hold-time": 60}})

    def type_secret(self):
        self.type(self.secret())

    # --- the serial line
    def mark(self):
        with self.lock:
            return len(self.buf)

    @staticmethod
    def clean(b):
        t = b.decode(errors='replace')
        return re.sub(r'\x1b\[[0-9;?!]*[a-zA-Z]|\x1b\][^\x07]*\x07|\x1b[=>()][0-9A-B]?|\r', '', t)

    def text_since(self, at):
        with self.lock:
            return self.clean(bytes(self.buf[at:]))

    def wait_serial(self, pattern, at, timeout):
        end = time.time() + timeout
        while time.time() < end:
            if re.search(pattern, self.text_since(at)):
                return True
            time.sleep(0.5)
        return False

    def send(self, text):
        self.sock.sendall(text.encode())

    def send_secret(self, timeout=30):
        """The password, only when the line ends at a Password: prompt."""
        end = time.time() + timeout
        while time.time() < end:
            with self.lock:
                tail = self.clean(bytes(self.buf[-300:])).rstrip()
            if tail.endswith('assword:'):
                self.sock.sendall(self.secret().encode() + b'\n')
                return True
            time.sleep(0.3)
        return False

    def run(self, cmd, timeout=90):
        """A command on the serial shell; its output, or None."""
        n = secrets.randbelow(10 ** 9)
        at = self.mark()
        self.send("echo RTB''EG%d; %s; echo RTE''ND%d\n" % (n, cmd, n))
        end = time.time() + timeout
        while time.time() < end:
            t = self.text_since(at)
            m = re.search(r'\nRTBEG%d\n(.*?)\n?RTEND%d' % (n, n), t, re.S)
            if m:
                return m.group(1)
            time.sleep(0.3)
        return None


# ---------------------------------------------------------------- pages

# Where the Welcome's and Install Zirah's buttons are (1440x900; the 0.9.7 and 0.9.8 pictures)
CONTINUE = (1164, 778)
WELCOME = dict(get_started=(1157, 778), name=(972, 259), password=(847, 428), again=(1097, 428),
               startup_password=(1012, 540), startup_again=(1142, 540), recovery_tick=(490, 598), recovery_card=(1200, 590),
               start_using=(1109, 778))
# The Welcome's list of steps on its left: it changes when the page moves on, and the pages'
# own movement (the first one's greetings, a button under the mouse) doesn't count
WELCOME_STEPS = (205, 195, 425, 735)
# install: the Install Zirah button, 54 px higher since 0.9.11's "Will Zirah work on this
# computer?" strip under the two cards (src/welcome/ChoicePage.qml)
INSTALL = dict(install=(555, 638), language=(1164, 778), where_next=(1182, 778), before=(1164, 778), erase=(1147, 778))


def page(m, R, name, xy, wait=20, settle=True, box=None):
    """Click, wait until the page changes and settles, take its picture.
    box: only a change there counts, for pages that move by themselves."""
    before = m.frame()
    for attempt in (1, 2):
        m.click(*xy)
        end = time.time() + wait * m.slow
        changed = False
        while time.time() < end:
            time.sleep(0.7)
            if m.rows_differ(before, m.frame(), box) > (20 if box else 60):
                changed = True; break
        if changed:
            break
    if settle:
        m.settle(15 * m.slow)
    m.shot(name)
    if not changed:
        R.add('NOTE', 'page ' + name, 'the screen did not change after two clicks (look at the picture)')
    return changed


def erase(m, R, target):
    """Click "Erase and install", and again while the target disk isn't being written: a
    click can be lost on a slow machine (x86-64 under emulation, 0.9.12; the button's own
    pressed look changes the screen, so the screen doesn't tell)."""
    size = os.path.getsize(target)
    for n in range(3):
        m.click(*INSTALL['erase'])
        end = time.time() + 90 * m.slow
        while time.time() < end and m.running() and os.path.getsize(target) == size:
            time.sleep(2)
        if not m.running() or os.path.getsize(target) != size:
            return
        R.add('NOTE', 'erase', 'nothing written to the disk after the click: clicking again')


def pixel(f, x, y):
    """(r, g, b) at x, y of a frame from Machine.frame()."""
    if f is None or y >= len(f) or 3 * x + 3 > len(f[y]):
        return (0, 0, 0)
    return tuple(f[y][3 * x:3 * x + 3])


def wait_for(m, test, timeout):
    """The first frame that passes test, or None after timeout seconds."""
    end = time.time() + timeout
    while True:
        f = m.frame()
        if test(f):
            return f
        if time.time() >= end:
            return None
        time.sleep(1)


# Continue's own blue (64,118,237) once it can be clicked; greyed out it's (155,182,245)
lit = lambda px: px[0] < 110 and px[2] > 200
# the recovery key's card: white (254,254,254) until it's ticked, then the soft "ok" green;
# pink (246,232,232) after Continue without the tick
ticked = lambda px: min(px) <= 235 and px[0] - px[1] <= 8


def field(m, xy, text=None, secret=False):
    m.click(*xy); time.sleep(0.6 * m.slow)
    if secret:
        m.type_secret()
    else:
        m.type(text)
    time.sleep(0.5 * m.slow)


def welcome(m, R, language_page):
    """The Welcome as a new person: Sam Lee, the test password, Standard,
    the start-up password on a computer without a security chip, the
    recovery key ticked, the rest as offered. None (and a FAIL) when a page
    doesn't move on: the rest would only click at the wrong page."""
    # the Welcome's Get started, lit: under x86-64's emulation the start-up screen can still be
    # up, and calm, after the serial line offers a login (26 Dec: the first click went to it and
    # the test was a page behind from then on)
    gs = WELCOME['get_started']
    if not wait_for(m, lambda f: lit(pixel(f, gs[0] - 44, gs[1] - 8)), 300 * m.slow):
        m.shot('no-welcome')
        R.add('FAIL', 'Welcome', 'not shown within %d s' % (300 * m.slow)); return None
    m.settle(30 * m.slow)
    m.shot('welcome')
    def step(name, xy, wait=20):
        if page(m, R, name, xy, wait, box=WELCOME_STEPS):
            return True
        R.add('FAIL', 'Welcome', 'stuck on the page before "%s"' % name)
        return False

    if not step('after-get-started', WELCOME['get_started']):
        return None
    if language_page and not step('your-account', CONTINUE):
        return None
    field(m, WELCOME['name'], 'Sam Lee')
    field(m, WELCOME['password'], secret=True)
    field(m, WELCOME['again'], secret=True)
    m.shot('account-filled')
    if not step('security', CONTINUE, wait=30):
        return None
    if m.arch == 'arm64':
        # no security chip: a start-up password
        field(m, WELCOME['startup_password'], secret=True)
        field(m, WELCOME['startup_again'], secret=True)
        m.shot('security-filled')
    if not step('recovery-key-INTERNAL', CONTINUE, wait=40):
        return None
    # "Making your key..." can take a minute (25 Dec, arm64 under hvf): the box to tick
    # comes with the key, and Continue lights up then
    if not wait_for(m, lambda f: lit(pixel(f, CONTINUE[0] - 44, CONTINUE[1] - 8)), 300 * m.slow):
        m.shot('no-recovery-key')
        R.add('FAIL', 'Welcome', 'the recovery key was not shown within %d s' % (300 * m.slow)); return None
    m.settle(10 * m.slow)
    m.shot('recovery-key-shown-INTERNAL')
    for attempt in (1, 2):
        m.click(*WELCOME['recovery_tick'])
        if wait_for(m, lambda f: ticked(pixel(f, *WELCOME['recovery_card'])), 6 * m.slow):
            break
    else:
        m.shot('recovery-key-not-ticked-INTERNAL')
        R.add('FAIL', 'Welcome', "the recovery key's box did not tick"); return None
    time.sleep(1 * m.slow)
    m.shot('recovery-key-ticked-INTERNAL')
    for name in ('look', 'browser', 'privacy', 'updates', 'professor', 'done'):
        if not step(name, CONTINUE):
            return None
    at = m.mark()
    m.click(*WELCOME['start_using'])
    time.sleep(40 * m.slow)
    m.settle(60 * m.slow)
    m.shot('desktop')
    return at


# ---------------------------------------------------------------- steps on the serial line

def wait_login(m, R, at, timeout, unlock=False):
    """Until the serial line offers a login (the computer is up). On a
    computer without a chip the start-up password is typed on screen first."""
    # the getty's prompt (escape codes may follow it on a release image's line)
    pattern = r'login: '
    if unlock and not m.dev and m.arch == 'arm64':
        for attempt in (1, 2):
            time.sleep(20)
            m.settle(60)
            m.shot('start-up-password')
            m.type_secret(); m.key('ret')
            if m.wait_serial(pattern, at, 240):
                return True
        m.shot('no-login')
        return False
    ok = m.wait_serial(pattern, at, timeout)
    if not ok:
        m.shot('no-login')
    return ok


def screen_sign_in(m):
    """The login screen: the one person's password (the field has the focus)."""
    if m.dev:
        return
    time.sleep(10 * m.slow)
    m.settle(40 * m.slow)
    m.shot('login-screen')
    m.type_secret(); m.key('ret')
    time.sleep(25 * m.slow)
    m.settle(60 * m.slow)
    m.shot('signed-in')


def serial_shell(m, R):
    """A root shell on the serial line: sam's login, then sudo -i (release
    images); root's automatic login (development images). sudo is run0 on
    Zirah. On the serial line polkit asks there ("AUTHENTICATING FOR
    org.freedesktop.systemd1.manage-units", 26 Dec, 0.9.8), and the password
    is answered there; if it asks on the shell's administrator card instead
    (as in the 0.9.8 tests by hand), it is typed on screen."""
    time.sleep(2)
    if not m.dev:
        at = m.mark()
        m.send('\n'); time.sleep(1.5)
        m.send('sam\n')
        if not m.send_secret(30):
            R.add('FAIL', 'serial sign-in', 'no Password: prompt after "sam"'); return False
        time.sleep(3 * m.slow)
        if m.run('true', 30 * m.slow) is None:
            R.add('FAIL', 'serial sign-in', 'no shell for sam: ' + m.text_since(at)[-200:].replace('\n', ' | ')); return False
        at = m.mark()
        m.send('sudo -i\n')
        if m.wait_serial(r'assword: ?$', at, 6 * m.slow):
            m.send_secret(5)
        else:
            time.sleep(3 * m.slow)
            m.settle(20 * m.slow)
            m.shot('administrator-card')
            m.type_secret(); m.key('ret')
        time.sleep(4 * m.slow)
    else:
        m.send('\n'); time.sleep(1.5)
    uid = m.run('id -u', 60 * m.slow)
    if uid is None or uid.strip().splitlines()[-1:] != ['0']:
        if not m.dev:
            m.shot('no-root-shell')
        R.add('FAIL', 'root shell', 'id -u gave %r' % uid); return False
    m.run('export TERM=dumb SYSTEMD_PAGER= SYSTEMD_COLORS=0 PAGER=cat COLUMNS=250; unset PROMPT_COMMAND', 30)
    return True


def person(m):
    return 'dev' if m.dev else 'sam'


def checks(m, R, version, known_failed, after_update=False, addon=None):
    """What every new version must pass, as root on the serial line."""
    out = m.run("sed -n 's/^IMAGE_VERSION=//p' /etc/os-release", 30)
    have = (out or '').strip().strip('"')
    R.check(have == version, 'version', 'IMAGE_VERSION=' + have, 'IMAGE_VERSION=%r, not %s' % (have, version))
    out = m.run('timeout %d systemctl is-system-running --wait 2>&1 | tail -1' % (240 * m.slow), 260 * m.slow)
    R.add('NOTE', 'system state', (out or 'no answer').strip())
    out = m.run('systemctl --failed --no-legend --plain | cut -d" " -f1', 60 * m.slow) or ''
    units = [u for u in out.split() if u.endswith(('.service', '.mount', '.socket', '.timer', '.path', '.target', '.device', '.swap', '.scope', '.slice'))]
    bad = [u for u in units if u not in known_failed]
    for u in units:
        if u in known_failed: R.add('KNOWN', 'failed unit', u)
    R.check(not bad, 'failed units', 'none', ' '.join(bad))
    if m.dev:
        R.add('SKIP', "the person's failed units", 'development image: nobody signed in on screen')
    else:
        out = m.run('systemctl --user -M sam@ --failed --no-legend --plain 2>&1 | cut -d" " -f1', 60 * m.slow)
        bad = [u for u in (out or '').split() if '.' in u]
        R.check(out is not None and not bad, "the person's failed units", 'none', ' '.join(bad) or 'no answer')
    out = m.run('find /usr/lib/systemd /etc/systemd -xtype l 2>/dev/null', 60 * m.slow)
    R.check(out is not None and not out.strip(), 'unit links', 'none broken', (out or 'no answer').strip().replace('\n', ' '))
    out = m.run("systemctl list-unit-files 'zirah-*' --state=bad --no-legend --plain", 60)
    R.check(out is not None and not out.strip(), 'unit files', 'none bad', (out or 'no answer').strip().replace('\n', ' '))
    out = m.run('coredumpctl list --no-pager --no-legend 2>/dev/null', 60) or ''
    crashes = [l for l in out.splitlines() if l.strip()]
    if after_update:
        # Only this start's count: the old version's own crashes from before
        # the update are kept on the disk too (0.9.8's zirah-downloads in the
        # login screen's account, fixed in 0.9.9: 26 Dec). They're noted. If
        # anything doesn't add up, every crash counts.
        up = m.run("echo $(( $(date +%s) - $(cut -d. -f1 /proc/uptime) ))", 30) or ''
        js = m.run('coredumpctl list --json=short --no-pager 2>/dev/null', 60)
        try:
            boot = int(up.strip().splitlines()[-1])
            dumps = json.loads(js.strip() or '[]') if js is not None else None
        except (ValueError, IndexError):
            boot, dumps = None, None
        if boot and isinstance(dumps, list) and len(dumps) == len(crashes) \
                and all(isinstance(d, dict) and isinstance(d.get('time'), int) for d in dumps):
            old = [c for c, d in zip(crashes, dumps) if d['time'] // 1000000 < boot - 5]
            crashes = [c for c, d in zip(crashes, dumps) if d['time'] // 1000000 >= boot - 5]
            if old:
                R.add('NOTE', 'crashes before the update', ' | '.join(' '.join(l.split()[:3] + l.split()[-3:]) for l in old))
    R.check(not crashes, 'crashes', 'none', ' | '.join(' '.join(l.split()[-3:]) for l in crashes))
    out = m.run("ss -Htulpn | awk '{print $1, $5}'", 60) or ''
    ports = sorted(set(l for l in out.splitlines() if l.strip()))
    open_bad = [p for p in ports if re.search(r':(6566|5355)$', p)]
    R.check(not open_bad, 'ports', 'listening: ' + (', '.join(ports) or 'nothing'), 'open: ' + ', '.join(open_bad))
    out = m.run('resolvectl llmnr 2>&1', 30) or ''
    on = [l for l in out.splitlines() if re.search(r':\s*(yes|resolve)\s*$', l)]
    R.check(not on, 'LLMNR', 'off everywhere', ' | '.join(on))
    # Linux's Wi-Fi rules read at the start (cfg80211 loads in the initrd, where only
    # Zirah's /etc/alternatives links make regulatory.db readable: 0.9.11 had none)
    out = m.run('journalctl -b -k -q --no-pager -o cat | grep -c "firmware load for regulatory.db failed"', 60)
    R.check(out is not None and out.strip().splitlines()[-1:] == ['0'], 'Wi-Fi rules', 'regulatory.db read', 'regulatory.db not read at the start')
    # Swap as /dev/...: turned on inside zirah-swap.service's wall, /proc/swaps said "/dm-6" (0.9.11);
    # zirah-swap-on.service turns it on with no mount namespace
    out = m.run("awk 'NR > 1 && $1 !~ /^\\/dev\\// {print $1}' /proc/swaps", 30)
    R.check(out is not None and not out.strip(), 'swap paths', 'all under /dev', (out or 'no answer').strip().replace('\n', ' '))
    out = m.run('journalctl -b -p err -q --no-pager -o cat | grep -v -i -E "^(audit|kernel)" | sort | uniq -c | sort -rn | head -8', 90)
    R.add('NOTE', 'errors in the journal', (out or 'none').strip().replace('\n', ' | ')[:900])
    if after_update:
        h = '/home/' + person(m)
        out = m.run('cd %s && sha256sum -c before.sha 2>&1; cd /' % h, 60)
        R.check(out is not None and out.count(': OK') == 2, "the person's files", 'both the same', (out or 'no answer').strip().replace('\n', ' | '))
        if addon:
            out = m.run('test -e /usr/lib/extension-release.d/extension-release.%s && echo merged; ls /var/lib/zirah/addons/%s 2>&1' % (addon, addon), 30) or ''
            R.check('merged' in out, 'add-on ' + addon, 'came along: ' + out.replace('\n', ' '), 'not merged: ' + out.replace('\n', ' '))
        out = m.run('test -e /run/zirah/lend-swap-part && echo there || echo none', 30)
        R.add('NOTE', "Lend's swap mark", (out or '').strip())
        apparmor_checks(m, R)


# AppArmor's sources that apparmor.service loads: the top-level files of
# /etc/apparmor.d (not its folders), less those it skips and the disabled
# ones, each compiled without the cache and compared with the cache's copy.
# Debian's apparmor_parser 4.1.0 doesn't always make the same bytes from one
# source: usr.sbin.cupsd came out four ways in 140 compiles (52+21+21+6 of
# 100), all of one size, one way with no address randomisation (setarch -R),
# and the cache holds whichever its start-up compile made (29 Dec, 0.9.11
# arm64). So one that differs is compiled again, up to 200 times (0.07 s
# each), until it is the cache's; one of another size is no variant of it.
AA_TRIES = 200
AA_COMPARE = (
    'c=$(apparmor_parser --print-cache-dir 2>/dev/null); t=$(mktemp); n=0; '
    'for f in /etc/apparmor.d/*; do [ -f "$f" ] || continue; b=${f##*/}; '
    'case "$b" in README|*~|*.dpkg-*|*.rpmnew|*.rpmsave|*.orig|*.rej) continue;; esac; '
    '[ -e "/etc/apparmor.d/disable/$b" ] && continue; n=$((n+1)); '
    'if ! apparmor_parser -Q -T -S "$f" > "$t" 2>/dev/null; then echo "ERROR $b"; '
    'elif [ ! -e "$c/$b" ]; then echo "MISSING $b"; '
    'elif ! cmp -s "$t" "$c/$b"; then k=1; '
    'while [ $k -lt %d ] && [ "$(stat -c %%s "$t")" = "$(stat -c %%s "$c/$b")" ]; do '
    'apparmor_parser -Q -T -S "$f" > "$t" 2>/dev/null; k=$((k+1)); cmp -s "$t" "$c/$b" && break; done; '
    'if cmp -s "$t" "$c/$b"; then echo "AGAIN $b $k"; else echo "DIFF $b $k"; fi; fi; done; '
    'rm -f "$t"; echo "CHECKED $n $c"') % AA_TRIES
CHAT_UNIT = 'app-zirah-org.zirah.Chat-check.service'


def apparmor_checks(m, R):
    """After an update: AppArmor's compiled profiles are this version's, and
    a sealed app starts. Every file in the image has one fixed time
    (mkosi.conf SourceDateEpoch=), and apparmor_parser takes a compiled
    profile in /var/cache/apparmor as current while its source's time is
    unchanged, so an updated computer kept the profiles of the version it
    first started. 0.9.11 passed this test with only failed units looked at,
    and on every computer updated from 0.9.10 Zirah Chat didn't start
    ("zirah-seal: can't start /usr/bin/zirah-chat: Permission denied": the
    old zirah-seal; zirah-version-changed clears the cache since 29 Dec)."""
    # 1. each profile compiled now, without the cache, against the cache's copy
    out = m.run(AA_COMPARE, 300 * m.slow)
    got = {}
    for l in (out or '').splitlines():
        k, _, v = l.strip().partition(' ')
        if k in ('DIFF', 'AGAIN', 'MISSING', 'ERROR'):
            got.setdefault(k, []).append(v.split(' '))
        elif k == 'CHECKED':
            got['CHECKED'] = v.split(' ', 1) + ['']
    if 'CHECKED' not in got or not got['CHECKED'][0].isdigit() or int(got['CHECKED'][0]) == 0:
        R.add('FAIL', 'AppArmor profiles', 'not compared: ' + (out or 'no answer').strip().replace('\n', ' | ')[-300:])
    else:
        n, cache = int(got['CHECKED'][0]), got['CHECKED'][1]
        names = lambda k: [v[0] for v in got.get(k, [])]
        old, broken, missing = names('DIFF'), names('ERROR'), names('MISSING')
        if missing:
            R.add('NOTE', 'AppArmor profiles not in the cache',
                  ('none of the %d kept in %s' % (n, cache or '(no cache folder)')) if len(missing) == n
                  else '%d (compiled at each start): %s' % (len(missing), ' '.join(missing)))
        if got.get('AGAIN'):
            R.add('NOTE', 'AppArmor profiles compiled again', "the cache's bytes at last (apparmor_parser doesn't make the same ones each time): "
                  + ', '.join('%s at compile %s' % (v[0], v[1] if len(v) > 1 else '?') for v in got['AGAIN']))
        bad = (["an older version's in %s: %s" % (cache, ' '.join(old))] if old else []) + \
              (["don't compile: " + ' '.join(broken)] if broken else [])
        R.check(not bad, 'AppArmor profiles',
                "the compiled ones are this version's (%d of %d compared in %s)" % (n - len(missing), n, cache),
                '; '.join(bad))
    # 2. a sealed app starts as the dock starts it: Zirah Chat's window, through zirah-seal
    if m.dev:
        R.add('SKIP', 'a sealed app starts', 'development image: nobody signed in on screen')
        return
    uid = (m.run('id -u sam', 30) or '').strip().splitlines()[-1:]
    uid = uid[0] if uid and uid[0].isdigit() else '1000'
    um = 'systemctl --user -M sam@ '
    way = (m.run(um + "show-environment 2>/dev/null | sed -n 's/^WAYLAND_DISPLAY=//p'", 30) or '').strip().splitlines()[-1:]
    way = way[0] if way and re.match(r'^wayland-\d+$', way[0]) else 'wayland-1'
    m.run(um + 'stop %s 2>/dev/null; %s reset-failed %s 2>/dev/null; true' % (CHAT_UNIT, um, CHAT_UNIT), 60)
    before = (m.run('pgrep -u sam -x zirah-chat', 30) or '').split()
    since = (m.run('date +%s', 30) or '').strip().splitlines()[-1:]
    since = since[0] if since and since[0].isdigit() else ''
    out = m.run('runuser -u sam -- env XDG_RUNTIME_DIR=/run/user/{u} DBUS_SESSION_BUS_ADDRESS=unix:path=/run/user/{u}/bus '
                'systemd-run --user --unit={unit} -E QT_QPA_PLATFORM=wayland -E WAYLAND_DISPLAY={w} -E XDG_CURRENT_DESKTOP=Zirah '
                '/usr/bin/zirah-chat 2>&1; echo rc=$?'.format(u=uid, unit=CHAT_UNIT, w=way), 60 * m.slow)
    if out is None or 'rc=0' not in out:
        R.add('FAIL', 'a sealed app starts', 'systemd-run: ' + (out or 'no answer').strip().replace('\n', ' | ')[-300:])
        return
    time.sleep(40)
    m.shot('chat-started')
    st = {}
    for l in (m.run(um + 'show -p ActiveState -p SubState -p Result -p ExecMainStatus ' + CHAT_UNIT, 60) or '').splitlines():
        k, _, v = l.strip().partition('=')
        st[k] = v
    labels = (m.run('for p in $(pgrep -u sam -x zirah-chat); do cat /proc/$p/attr/apparmor/current 2>/dev/null'
                    ' || cat /proc/$p/attr/current; done | sort -u | tr "\\n" " "', 30) or '').strip()
    when = ('--since=@' + since) if since else '-b'
    denied = m.run('journalctl %s -o cat --no-pager 2>/dev/null | grep -F \'apparmor="DENIED"\' | grep -E \'profile="zirah-seal("|//)\' | head -5' % when, 90)
    denied = [l.strip() for l in (denied or '').splitlines() if 'DENIED' in l]
    active = st.get('ActiveState') == 'active'
    # one window at a time (src/common/instancesocket.h): a second start hands over and ends well
    handed = bool(before) and st.get('Result') == 'success' and st.get('ExecMainStatus') == '0'
    if active or handed:
        R.check(not denied, 'a sealed app starts',
                'Zirah Chat %s after 40 s (%s), no AppArmor denial for zirah-seal'
                % ('still running' if active else 'handed over to its open window', labels or 'no label'),
                'Zirah Chat runs, but zirah-seal was denied: ' + ' | '.join(l[:220] for l in denied))
    else:
        log = m.run('journalctl %s _SYSTEMD_USER_UNIT=%s -o cat --no-pager 2>/dev/null | tail -4' % (when, CHAT_UNIT), 60) or ''
        R.add('FAIL', 'a sealed app starts', 'Zirah Chat not running after 40 s (%s, %s, exit status %s)%s%s' % (
            st.get('ActiveState', '?'), st.get('Result', '?'), st.get('ExecMainStatus', '?'),
            ('; denied: ' + ' | '.join(l[:220] for l in denied)) if denied else '; no AppArmor denial',
            ('; its log: ' + log.strip().replace('\n', ' | ')[-300:]) if log.strip() else ''))
    m.run(um + 'stop %s 2>/dev/null; %s reset-failed %s 2>/dev/null; true' % (CHAT_UNIT, um, CHAT_UNIT), 60)


def power_off(m, R):
    m.send('systemctl poweroff\n')
    if not m.wait_exit(180 * m.slow):
        R.add('NOTE', 'power off', 'still running after %d s: stopped' % (180 * m.slow))
        m.stop()
    else:
        m.stop()


# ---------------------------------------------------------------- the install mark (Install Zirah's)

def esp_lba(img):
    with open(img, 'rb') as f:
        f.seek(512); h = f.read(92)
        if h[:8] != b'EFI PART':
            raise SystemExit(img + ': no GPT')
        lba, n, size = struct.unpack('<QII', h[72:88])
        f.seek(lba * 512)
        for _ in range(n):
            e = f.read(size)
            # C12A7328-F81F-11D2-BA4B-00A0C93EC93B, as stored
            if e[:16] == bytes.fromhex('28732ac11ff8d211ba4b00a0c93ec93b'):
                return struct.unpack('<Q', e[32:40])[0]
    raise SystemExit(img + ': no EFI system partition')


def write_mark(img):
    """/loader/zirah/installed on the image's ESP (FAT32): the computer was
    installed by Install Zirah, so it starts as an installed one, not a stick."""
    base = esp_lba(img) * 512
    f = open(img, 'r+b')
    f.seek(base); bs = f.read(512)
    bps = struct.unpack('<H', bs[11:13])[0]; spc = bs[13]; rsv = struct.unpack('<H', bs[14:16])[0]
    nfats = bs[16]; fatsz = struct.unpack('<I', bs[36:40])[0]; rootclus = struct.unpack('<I', bs[44:48])[0]
    fsinfo = struct.unpack('<H', bs[48:50])[0]
    csize = bps * spc
    fat_off = base + rsv * bps
    data_off = base + (rsv + nfats * fatsz) * bps
    f.seek(fat_off); fat = list(struct.unpack('<%dI' % (fatsz * bps // 4), f.read(fatsz * bps)))
    coff = lambda c: data_off + (c - 2) * csize

    def chain(c):
        out = []
        while 2 <= c < 0x0FFFFFF8:
            out.append(c); c = fat[c] & 0x0FFFFFFF
        return out

    def readdir(c):
        ents = []
        for cl in chain(c):
            f.seek(coff(cl)); buf = f.read(csize)
            ents += [(cl, i, buf[i:i + 32]) for i in range(0, csize, 32)]
        return ents

    def names(c):
        out, lfn = [], {}
        for cl, i, e in readdir(c):
            if e[0] == 0: break
            if e[0] == 0xE5: lfn = {}; continue
            if e[11] == 0x0F:
                lfn[e[0] & 0x1F] = (e[1:11] + e[14:26] + e[28:32]).decode('utf-16le', 'replace').split('\x00')[0]; continue
            short = e[0:8].decode('latin1').rstrip(); ext = e[8:11].decode('latin1').rstrip()
            sn = short + ('.' + ext if ext else '')
            long = ''.join(lfn[k] for k in sorted(lfn)) if lfn else sn
            lfn = {}
            out.append((long, (struct.unpack('<H', e[20:22])[0] << 16) | struct.unpack('<H', e[26:28])[0]))
        return out

    def find(path):
        c = rootclus
        for part in [p for p in path.split('/') if p]:
            hit = [n for n in names(c) if n[0].lower() == part.lower()]
            if not hit: return None
            c = hit[0][1]
        return c

    t = time.localtime()
    fdate = ((t.tm_year - 1980) << 9) | (t.tm_mon << 5) | t.tm_mday
    ftime = (t.tm_hour << 11) | (t.tm_min << 5) | (t.tm_sec // 2)
    nclus = (struct.unpack('<I', bs[32:36])[0] - rsv - nfats * fatsz) // spc
    taken = []

    def alloc():
        for c in range(3, min(len(fat), nclus + 2)):
            if fat[c] & 0x0FFFFFFF == 0:
                fat[c] = 0x0FFFFFFF; taken.append(c); return c
        raise SystemExit('ESP full')

    def sfn(name11, attr, clus, size, case=0):
        return name11 + bytes([attr, case, 0]) + struct.pack('<HHHHHHHI', ftime, fdate, fdate, clus >> 16, ftime, fdate, clus & 0xFFFF, size)

    def lfn_entries(long, short11):
        chk = 0
        for b in short11: chk = (((chk & 1) << 7) + (chk >> 1) + b) & 0xFF
        u = [ord(ch) for ch in long] + [0]
        n = (len(u) + 12) // 13
        u += [0xFFFF] * (n * 13 - len(u))
        pk = lambda xs: b''.join(struct.pack('<H', x) for x in xs)
        return [bytes([k | (0x40 if k == n else 0)]) + pk(u[(k - 1) * 13:(k - 1) * 13 + 5]) + bytes([0x0F, 0, chk])
                + pk(u[(k - 1) * 13 + 5:(k - 1) * 13 + 11]) + b'\0\0' + pk(u[(k - 1) * 13 + 11:k * 13]) for k in range(n, 0, -1)]

    def add(dirc, entries):
        run = []
        for cl, i, e in readdir(dirc):
            if e[0] in (0, 0xE5):
                run.append((cl, i))
                if len(run) == len(entries): break
            else:
                run = []
        if len(run) < len(entries): raise SystemExit('ESP directory full')
        for (cl, i), e in zip(run, entries):
            f.seek(coff(cl) + i); f.write(e)

    loader = find('loader')
    if loader is None: raise SystemExit('no /loader on the ESP')
    if find('loader/zirah/installed') is not None: return
    zd = find('loader/zirah')
    if zd is None:
        zd = alloc()
        f.seek(coff(zd)); f.write(b'\0' * csize)
        f.seek(coff(zd)); f.write(sfn(b'.          ', 0x10, zd, 0) + sfn(b'..         ', 0x10, 0 if loader == rootclus else loader, 0))
        add(loader, [sfn(b'ZIRAH      ', 0x10, zd, 0, case=0x08)])
    text = b"Zirah was installed on this disk by Install Zirah: its data partition is encrypted.\n"
    fc = alloc()
    f.seek(coff(fc)); f.write(text + b'\0' * (csize - len(text)))
    short = b'INSTAL~1   '
    add(zd, lfn_entries('installed', short) + [sfn(short, 0x20, fc, len(text))])
    raw = struct.pack('<%dI' % len(fat), *fat)
    for k in range(nfats):
        f.seek(fat_off + k * fatsz * bps); f.write(raw)
    f.seek(base + fsinfo * bps); fi = bytearray(f.read(512))
    if fi[0:4] == b'RRaA' and fi[484:488] == b'rrAa':
        free = struct.unpack('<I', fi[488:492])[0]
        if free != 0xFFFFFFFF:
            fi[488:492] = struct.pack('<I', free - len(taken))
        f.seek(base + fsinfo * bps); f.write(fi)
    f.close()


# ---------------------------------------------------------------- the tests

def clone(src, dst):
    if os.path.exists(dst): os.remove(dst)
    subprocess.run(['cp', '-c', src, dst], check=True)
    os.chmod(dst, 0o644)


def cmd_prepare(arch, old, d, dev, addon, baseurl):
    if not os.path.isfile(old):
        raise SystemExit('no image ' + old)
    os.makedirs(d, exist_ok=True)
    R = Results(d)
    m = Machine(arch, d, dev)
    base, disk = os.path.join(m.m, 'old.raw'), os.path.join(m.m, 'disk.qcow2')
    for f in (disk, os.path.join(m.m, 'vars.fd')):
        if os.path.exists(f): os.remove(f)
    shutil.rmtree(os.path.join(m.m, 'tpm'), ignore_errors=True)
    clone(old, base)
    write_mark(base)
    # the computer's changes go to a qcow2 over the copy (a raw disk fills up at its first start on the Mac)
    subprocess.run(['qemu-img', 'create', '-q', '-f', 'qcow2', '-b', base, '-F', 'raw', disk, '24G'], check=True)
    R.add('NOTE', 'computer', 'a copy of %s with the install mark' % old)
    m.start(disk)
    at = m.mark()
    if not wait_login(m, R, at, 600 * m.slow):
        R.add('FAIL', 'first start', 'no login on the serial line'); m.stop(); R.end()
    R.add('PASS', 'first start', 'up')
    if not dev and welcome(m, R, language_page=True) is None:
        m.stop(); R.end()
    if not serial_shell(m, R):
        m.shot('no-shell'); m.stop(); R.end()
    h = '/home/' + person(m)
    out = m.run('mkdir -p %s/Documents && echo "Before the update, %s" > %s/Documents/before.txt && head -c 3000000 /dev/urandom > %s/Documents/random.bin'
                ' && (cd %s && sha256sum Documents/before.txt Documents/random.bin > before.sha) && chown -R %s: %s/Documents %s/before.sha && echo made'
                % (h, time.strftime('%d %b %H:%M'), h, h, h, person(m), h, h), 60)
    R.check(out is not None and 'made' in out, "the person's files", 'two files in Documents', repr(out))
    ver = (m.run("sed -n 's/^IMAGE_VERSION=//p' /etc/os-release", 30) or '').strip()
    R.add('NOTE', 'old version', ver)
    if baseurl:
        # the add-on from the channel served here (the last release's, as published)
        m.run("mkdir -p /etc/zirah && printf '[Updates]\\nBaseURL=%s\\n' > /etc/zirah/updates.conf && systemctl restart zirah-updated" % baseurl, 60)
        time.sleep(3)
    if addon:
        m.run('busctl --system call org.zirah.Updates /org/zirah/Updates org.zirah.Updates1 InstallAddon s %s; echo rc=$?' % addon, 60)
        ok = False
        for _ in range(60):
            out = m.run("ls /var/lib/zirah/addons/%s 2>/dev/null | grep -c '\\.raw$'" % addon, 30)
            if out and out.strip().splitlines()[-1:] != ['0']:
                ok = True; break
            time.sleep(10)
        R.check(ok, 'add-on ' + addon, 'downloaded (merged at the next start)',
                'not downloaded in 10 min: ' + (m.run('journalctl -u zirah-updated -n 5 --no-pager -o cat', 30) or '').replace('\n', ' | '))
    m.shot('prepared')
    power_off(m, R)
    if R.failed == 0:
        # the prepared computer, as every update test starts it (a second try too)
        for a, b in (('disk.qcow2', 'prepared.qcow2'), ('vars.fd', 'prepared-vars.fd')):
            os.replace(os.path.join(m.m, a), os.path.join(m.m, b))
        os.chmod(os.path.join(m.m, 'prepared.qcow2'), 0o444)
        if os.path.isdir(os.path.join(m.m, 'tpm')):
            shutil.rmtree(os.path.join(m.m, 'prepared-tpm'), ignore_errors=True)
            os.rename(os.path.join(m.m, 'tpm'), os.path.join(m.m, 'prepared-tpm'))
    R.end()


def cmd_update(arch, d, baseurl, version, dev, addon, known):
    R = Results(d)
    m = Machine(arch, d, dev)
    base, disk = os.path.join(m.m, 'prepared.qcow2'), os.path.join(m.m, 'update.qcow2')
    if not os.path.exists(base):
        raise SystemExit('not prepared: ' + base + ' (release-test.py prepare)')
    # each try starts from the prepared computer: its disk, firmware variables and chip
    if os.path.exists(disk): os.remove(disk)
    subprocess.run(['qemu-img', 'create', '-q', '-f', 'qcow2', '-b', base, '-F', 'qcow2', disk], check=True)
    shutil.copy(os.path.join(m.m, 'prepared-vars.fd'), os.path.join(m.m, 'vars.fd'))
    if os.path.isdir(os.path.join(m.m, 'prepared-tpm')):
        shutil.rmtree(os.path.join(m.m, 'tpm'), ignore_errors=True)
        subprocess.run(['cp', '-cR', os.path.join(m.m, 'prepared-tpm'), os.path.join(m.m, 'tpm')], check=True)
    m.start(disk)
    at = m.mark()
    if not wait_login(m, R, at, 900 * m.slow, unlock=True):
        R.add('FAIL', 'start before the update', 'no login on the serial line'); m.stop(); R.end()
    screen_sign_in(m)
    if not serial_shell(m, R):
        m.stop(); R.end()
    old = (m.run("sed -n 's/^IMAGE_VERSION=//p' /etc/os-release", 30) or '').strip()
    R.add('NOTE', 'before the update', old)
    m.run("mkdir -p /etc/zirah && printf '[Updates]\\nBaseURL=%s\\n' > /etc/zirah/updates.conf && systemctl restart zirah-updated" % baseurl, 60)
    time.sleep(3)
    call = 'busctl --system call org.zirah.Updates /org/zirah/Updates org.zirah.Updates1 '
    prop = "busctl --system get-property org.zirah.Updates /org/zirah/Updates org.zirah.Updates1 Available Ready State Progress | tr '\\n' ' '"
    m.run(call + 'Check', 120)
    t0, asked, last, seen = time.time(), False, '', None
    limit = int(os.environ.get('ZIRAH_TEST_UPDATE_MINUTES', 45 if arch == 'arm64' else 150)) * 60
    while time.time() - t0 < limit:
        time.sleep(15)
        out = m.run(prop, 60) or ''
        v = re.findall(r'"([^"]*)"|(\d+)', out)
        vals = [a or b for a, b in v]
        if len(vals) >= 4:
            avail, ready, state, prog = vals[:4]
            if (avail, ready, state) != seen:
                R.add('NOTE', 'update', 'available %s, ready %s, %s, %s%%' % (avail or '-', ready or '-', state, prog))
                seen = (avail, ready, state)
            if ready == version:
                break
            if avail == version and not asked and state in ('idle', 'available', ''):
                m.run(call + 'Download', 60); asked = True
        last = out
    else:
        R.add('FAIL', 'update download', 'not ready in %d min (last: %s)' % (limit // 60, last.strip()))
        m.run('journalctl -u zirah-updated -n 30 --no-pager -o cat > /dev/null', 30)
        m.shot('not-ready'); m.stop(); R.end()
    R.add('PASS', 'update download', '%s ready in %d min' % (version, (time.time() - t0) // 60))
    out = m.run(call + 'Status', 60) or ''
    fetched = re.search(r'"fetched"\s*:\s*(\d+)', out)
    if fetched:
        R.add('NOTE', 'downloaded', '%.0f MB' % (int(fetched.group(1)) / 1e6))
    m.shot('update-ready')
    at = m.mark()
    m.send(call + 'RestartToUpdate\n')
    if not wait_login(m, R, at, 900 * m.slow, unlock=True):
        R.add('FAIL', 'start after the update', 'no login on the serial line'); m.stop(); R.end()
    R.add('PASS', 'start after the update', 'up')
    screen_sign_in(m)
    if not serial_shell(m, R):
        m.stop(); R.end()
    checks(m, R, version, known, after_update=True, addon=addon)
    m.shot('after-update')
    power_off(m, R)
    if R.failed == 0 and not KEEP:
        for f in ('update.qcow2', 'prepared.qcow2', 'old.raw'):
            p = os.path.join(m.m, f)
            if os.path.exists(p): os.chmod(p, 0o644); os.remove(p)
    R.end()


def cmd_fresh(arch, image, d, version, dev, known, dvd=False):
    if not os.path.isfile(image):
        raise SystemExit('no image ' + image)
    if dvd and not image.endswith('.iso'):
        raise SystemExit('--dvd: IMAGE is an .iso')
    os.makedirs(d, exist_ok=True)
    R = Results(d)
    m = Machine(arch, d, dev)
    # IMAGE may be a .qcow2 (a compressed copy of the image, to save room): the stick is then a qcow2 over it
    sq = image.endswith('.qcow2')
    stick, target = os.path.join(m.m, 'stick.qcow2' if sq else 'stick.raw'), os.path.join(m.m, 'target.qcow2')
    for f in (target, stick, os.path.join(m.m, 'vars.fd')):
        if os.path.exists(f): os.remove(f)
    shutil.rmtree(os.path.join(m.m, 'tpm'), ignore_errors=True)
    # a stick of 16 GB: under ~8.6 GB the stick's first start can't make its parts (repart) and hangs
    what = 'DVD start' if dvd else 'stick start'
    if dvd:
        stick = None
    elif sq:
        subprocess.run(['qemu-img', 'create', '-q', '-f', 'qcow2', '-b', os.path.abspath(image), '-F', 'qcow2',
                        stick, '16G'], check=True)
    else:
        clone(image, stick)
        os.truncate(stick, 16 * 1024 ** 3)
    subprocess.run(['qemu-img', 'create', '-q', '-f', 'qcow2', target, '40G'], check=True)
    if dvd:
        m.start(target, dvd=os.path.abspath(image))
    else:
        m.start(target, stick=stick)
    at = m.mark()
    if not m.wait_serial(r'login: ', at, 900 * m.slow):
        m.shot(what.replace(' ', '-') + '-no-login'); R.add('FAIL', what, 'no login on the serial line'); m.stop(); R.end()
    R.add('PASS', what, 'up')
    time.sleep(10 * m.slow)
    m.settle(60 * m.slow)
    m.shot('install-or-try')
    page(m, R, 'language', INSTALL['install'], wait=30)
    page(m, R, 'where', INSTALL['language'])
    page(m, R, 'before', INSTALL['where_next'])
    page(m, R, 'install-page', INSTALL['before'])
    t0 = time.time()
    erase(m, R, target)
    # the installed page restarts by itself; -no-reboot makes QEMU quit (the stick is out)
    n = 0
    while m.running() and time.time() - t0 < 60 * 60:
        time.sleep(5)
        if time.time() - t0 > 60 * (n + 1) * m.slow and m.running():
            n += 1
            try:
                m.shot('installing-%d' % n)
            except OSError:
                pass
    if m.running():
        R.add('FAIL', 'install', 'still running after 60 min'); m.stop(); R.end()
    m.stop()
    R.add('PASS', 'install', 'Erase and install to the restart: %d s' % (time.time() - t0))
    if stick:
        os.remove(stick)
    m.start(target)
    at = m.mark()
    if not wait_login(m, R, at, 1200 * m.slow):
        R.add('FAIL', 'first start from the disk', 'no login on the serial line'); m.stop(); R.end()
    R.add('PASS', 'first start from the disk', 'up')
    if not dev and welcome(m, R, language_page=False) is None:
        m.stop(); R.end()
    if not serial_shell(m, R):
        m.stop(); R.end()
    checks(m, R, version, known)
    out = m.run('lsblk -o NAME,SIZE,TYPE,FSTYPE,PARTLABEL --noheadings 2>&1 | head -20', 30)
    R.add('NOTE', 'disk', (out or '').strip().replace('\n', ' | ')[:600])
    power_off(m, R)
    if R.failed == 0 and not KEEP:
        os.remove(target)
    R.end()


KEEP = False


def main():
    global KEEP
    signal.signal(signal.SIGTERM, on_signal)
    signal.signal(signal.SIGINT, on_signal)
    signal.signal(signal.SIGHUP, on_signal)
    a = sys.argv[1:]
    KEEP = '--keep-disks' in a
    a = [x for x in a if x != '--keep-disks']
    if not a or a[0] in ('-h', '--help'):
        print(__doc__); sys.exit(0 if a else 1)
    dev = '--dev' in a
    dvd = '--dvd' in a
    a = [x for x in a if x != '--dvd']
    known, addon, pos, i, baseurl = [], 'dict-deu', [], 0, None
    while i < len(a):
        if a[i] == '--baseurl':
            baseurl = a[i + 1]; i += 2; continue
        if a[i] == '--known-failed':
            known.append(a[i + 1]); i += 2; continue
        if a[i] == '--addon':
            addon = a[i + 1] if a[i + 1] != 'none' else None; i += 2; continue
        if a[i] != '--dev':
            pos.append(a[i])
        i += 1
    cmd = pos[0]
    if cmd == 'stop':
        m = Machine('arm64', pos[1], dev)
        m.stop(); print('stopped'); return
    arch = pos[1]
    if arch not in ('arm64', 'x86-64'):
        raise SystemExit('ARCH: arm64 or x86-64')
    if cmd == 'prepare' and len(pos) == 4:
        cmd_prepare(arch, pos[2], pos[3], dev, addon, baseurl)
    elif cmd == 'update' and len(pos) == 5:
        cmd_update(arch, pos[2], pos[3], pos[4], dev, addon, known)
    elif cmd == 'fresh' and len(pos) == 5:
        cmd_fresh(arch, pos[2], pos[3], pos[4], dev, known, dvd)
    else:
        print(__doc__); sys.exit(1)


if __name__ == '__main__':
    main()
