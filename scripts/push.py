#!/usr/bin/env python3
"""Put newly compiled Zirah programs into a running test machine, without a
new image ("make push APP=notes").

    scripts/push.py TARGET FOLDER...

TARGET is the folder of out/ whose image "make run" (scripts/run.sh) is running;
FOLDER is a program folder of src/ (notes, files, shell…). This compiles them in
the build VM (scripts/dev.sh compile), stages what each folder installs (its
programs, stripped, and its other files, as an image build would), and sends
them in through the machine's second console (out/TARGET/push.sock, /dev/hvc0
inside, where development images log root in). The machine fetches the bundle
from a web server on this Mac that only it can reach (127.0.0.1, which QEMU's
network shows the machine as 10.0.2.2) and that stops when the push is done.

Inside, a file that hasn't changed is left alone; a changed one is swapped in
whole (programs already running keep the copy they started with) and keeps the
old one's owner, group, mode and capabilities, so setgid programs such as the
shell stay what they were. Only development images take it: a sealed image's
system is read-only. Only arm64: the build VM compiles for arm64, and x86-64
programs come only from image builds. What lives in mkosi/ (services,
AppArmor profiles, settings) isn't pushed: that needs a new image.
"""
import functools
import http.server
import os
import re
import secrets
import shutil
import socket
import subprocess
import sys
import threading
import time

VM = "ferrix-build"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
DEV = os.environ.get("ZIRAH_DEV_DIR", "/var/tmp/ferrix-dev")

# Runs inside the test machine, as root: fetch the bundle, swap in what changed.
# Every line meant for push.py starts with a tag; anything else is the console's echo.
INSTALL_SH = r"""#!/bin/sh
url=$1
d=$(mktemp -d /tmp/zirah-push.XXXXXX)
trap 'rm -rf "$d" /tmp/zirah-push.sh' EXIT
if ! touch /usr/.zirah-push 2>/dev/null; then
  echo "PUSH-FAIL this image's system is sealed (read-only): make push works on development images"; exit 1
fi
rm -f /usr/.zirah-push
python3 -c 'import sys, urllib.request; urllib.request.urlretrieve(sys.argv[1], sys.argv[2])' "$url/push.tgz" "$d/push.tgz" \
  || { echo "PUSH-FAIL couldn't fetch the bundle from the Mac ($url)"; exit 1; }
mkdir "$d/root" && tar xzf "$d/push.tgz" -C "$d/root" || { echo "PUSH-FAIL couldn't unpack the bundle"; exit 1; }
cd "$d/root"
same=0
for f in $(find . -type f | sort); do
  dest=${f#.}
  if [ -e "$dest" ] && cmp -s "$f" "$dest"; then same=$((same + 1)); continue; fi
  mkdir -p "$(dirname "$dest")"
  if [ -e "$dest" ]; then
    # Keep what the image gave the old file: owner and group first (chown clears setgid), then mode, then capabilities
    own=$(stat -c %u:%g "$dest"); mode=$(stat -c %a "$dest")
    caps=$(getcap "$dest" 2>/dev/null | sed 's/^[^ ]* //; s/^= //')
    cp "$f" "$dest.push-new" && chown "$own" "$dest.push-new" && chmod "$mode" "$dest.push-new" || { echo "PUSH-FAIL $dest"; exit 1; }
    [ -z "$caps" ] || setcap "$caps" "$dest.push-new"
    mv -f "$dest.push-new" "$dest" && echo "PUSH-CHANGED $dest $mode $own${caps:+ $caps}"
  else
    install -m "$(stat -c %a "$f")" "$f" "$dest" && echo "PUSH-ADDED $dest"
  fi
done
echo "PUSH-SAME $same"
# Programs still running from a file that was just replaced
for p in /proc/[0-9]*; do readlink "$p/exe" 2>/dev/null; done | sed -n 's/ (deleted)$//p' | sort -u | while read -r exe; do
  [ -e "$d/root$exe" ] && echo "PUSH-RUNNING $exe"
done
echo "PUSH-DONE"
"""


def die(msg, code=1):
    print(msg, file=sys.stderr)
    sys.exit(code)


class Console:
    """The machine's second console: a root shell on development images."""

    def __init__(self, path):
        self.s = socket.socket(socket.AF_UNIX)
        try:
            self.s.connect(path)
        except OSError:
            raise ConnectionError
        self.s.settimeout(0.3)

    def read(self, seconds):
        buf, end = b"", time.time() + seconds
        while time.time() < end:
            try:
                chunk = self.s.recv(65536)
                if not chunk:
                    break
                buf += chunk
            except socket.timeout:
                pass
        return re.sub(r"\x1b\[[0-9;?]*[a-zA-Z]|\x1b[()][0-9A-Za-z]|\r", "", buf.decode(errors="replace"))

    def ready(self, seconds):
        """Wait for a shell prompt; False if the console asks for a login."""
        end = time.time() + seconds
        while time.time() < end:
            self.s.sendall(b"\n")
            out = self.read(1.5)
            # A login prompt, not agetty's "login: root (automatic login)"
            if re.search(r"login:\s*$", out):
                return False
            if out.strip():
                return True
        raise TimeoutError

    def run(self, line, seconds):
        mark = "PUSH-END-%s" % secrets.token_hex(4)
        # The mark is built by the shell, so the echo of this line never contains it whole
        half = len(mark) // 2
        self.s.sendall(("%s; echo '%s''%s'\n" % (line, mark[:half], mark[half:])).encode())
        out, end = "", time.time() + seconds
        while mark not in out and time.time() < end:
            out += self.read(0.5)
        if mark not in out:
            raise TimeoutError
        return [l.strip() for l in out.split("\n")]


def serve(folder):
    handler = functools.partial(QuietHandler, directory=folder)
    httpd = http.server.ThreadingHTTPServer(("127.0.0.1", 0), handler)
    threading.Thread(target=httpd.serve_forever, daemon=True).start()
    return httpd


class QuietHandler(http.server.SimpleHTTPRequestHandler):
    def log_message(self, *args):
        pass


def main():
    if len(sys.argv) < 3:
        die(__doc__.split("\n\n")[1], 2)
    target, folders = sys.argv[1], sys.argv[2:]
    if not target.startswith("arm64"):
        die("make push works on arm64 test machines: the build VM compiles for arm64, and x86-64 programs come only from image builds (make image ARCH=x86-64)")
    for f in folders:
        if not os.path.isfile(os.path.join(ROOT, "src", f, "CMakeLists.txt")):
            die("src/%s isn't a program folder (make apps lists them)" % f)
    sock = os.path.join(ROOT, "out", target, "push.sock")
    # Is the machine there before spending a compile on it?
    try:
        Console(sock).s.close()
    except ConnectionError:
        die("No test machine is running for out/%s: start it with make run%s (one started before make push existed needs a restart)"
            % (target, "" if target == "arm64" else " TARGET=" + target))

    if subprocess.call([os.path.join(ROOT, "scripts", "dev.sh"), "compile"] + folders) != 0:
        sys.exit(1)

    # Stage what the folders install, as an image build does (stripped, under /usr), owned by root
    bundle = os.path.join(ROOT, "out", "push-" + target)
    shutil.rmtree(bundle, ignore_errors=True)
    os.makedirs(bundle)
    stage = DEV + "/push-stage"
    script = 'set -euo pipefail; s=%s; rm -rf "$s"; mkdir -p "$s"; ' % stage
    for f in folders:
        script += 'DESTDIR="$s" cmake -DCMAKE_INSTALL_DO_STRIP=1 -P %s/%s/cmake_install.cmake > /dev/null; ' % (DEV, f)
    script += 'tar --owner=0 --group=0 -czf %s/push.tgz -C "$s" .; rm -rf "$s"' % bundle
    if subprocess.call(["limactl", "shell", VM, "--", "bash", "-c", script], stdin=subprocess.DEVNULL) != 0:
        die("Staging the programs failed")
    with open(os.path.join(bundle, "install.sh"), "w") as f:
        f.write(INSTALL_SH)
    size = os.path.getsize(os.path.join(bundle, "push.tgz"))
    print("Pushing %s (%.1f MB) into the machine running out/%s" % (" ".join(folders), size / 1e6, target))

    httpd = serve(bundle)
    url = "http://10.0.2.2:%d" % httpd.server_address[1]
    try:
        con = Console(sock)
        try:
            if not con.ready(60):
                die("The machine's push console asks for a login: make push works on development images")
        except TimeoutError:
            die("The machine doesn't answer on its push console yet: wait until it has started, then try again")
        fetch = "python3 -c 'import sys, urllib.request; urllib.request.urlretrieve(sys.argv[1], sys.argv[2])' %s/install.sh /tmp/zirah-push.sh" % url
        try:
            lines = con.run("%s && sh /tmp/zirah-push.sh %s" % (fetch, url), 300)
        except TimeoutError:
            die("The machine didn't finish within 5 minutes")
    finally:
        httpd.shutdown()
        shutil.rmtree(bundle, ignore_errors=True)

    changed = [l.split()[1] for l in lines if l.startswith("PUSH-CHANGED ")]
    added = [l.split()[1] for l in lines if l.startswith("PUSH-ADDED ")]
    running = [l.split()[1] for l in lines if l.startswith("PUSH-RUNNING ")]
    fails = [l[len("PUSH-FAIL "):] for l in lines if l.startswith("PUSH-FAIL ")]
    same = next((l.split()[1] for l in lines if l.startswith("PUSH-SAME ")), "0")
    if fails or not any(l == "PUSH-DONE" for l in lines):
        die("Push FAILED: %s" % ("; ".join(fails) or "the machine gave no answer (is it a development image?)"))
    for p in changed:
        print("  replaced  " + p)
    for p in added:
        print("  added     " + p)
    if not changed and not added:
        print("Nothing to change: the machine already has these programs as compiled (%s files)" % same)
    else:
        print("%d replaced, %d added, %s unchanged" % (len(changed), len(added), same))
    if running:
        names = " ".join(os.path.basename(p) for p in running)
        print("Still running the old copy until restarted: %s" % names)
        if any(os.path.basename(p) in ("zirah-shell", "wayfire", "zirah-greeter") for p in running):
            print("(for the shell, log out and back in)")


if __name__ == "__main__":
    main()
