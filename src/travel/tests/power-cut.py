#!/usr/bin/python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Travel mode with the power cut in the middle.

tst_travel.cpp kills a trip at every step; but after a kill, what a program
wrote is still in memory and reaches the disk later. Here it doesn't: the trip
runs on ext4 file systems of its own, they're shut down at the same moment
(EXT4_IOC_SHUTDOWN), mounted again, and only what had reached the disk is
there. Then the trip is carried on, and everything compared byte for byte.

Not part of `make tests`: it needs root, in the build machine.

    sudo python3 power-cut.py [--trial PROGRAM] [--only WORD] [--jobs N] [--list]

Everything it makes (files, mounts, loop devices) is inside mount namespaces of
its own processes and in their memory, so all of it goes when they end.
"""
import argparse
import fcntl
import hashlib
import json
import os
import random
import re
import stat
import struct
import subprocess
import sys
import time
from concurrent.futures import ThreadPoolExecutor

SHUTDOWN = 0x8004587D           # EXT4_IOC_SHUTDOWN: _IOR('X', 125, __u32)
LOG, NOLOG = 1, 2               # what the file system was about to write down still gets there, or not
HOW = {LOG: "journal kept", NOLOG: "journal lost"}
TOP = "/run/zirah-power-cut"   # (the same for everyone: each process has its own mounts there)
ITEMS = ["Work", "Pictures/Family", "+Documents", ".config/zirah/clouds"]
PASSWORD = "velvet-harbour-nine-comet-lamp"

# With a file saved a moment before, perhaps only in memory yet; then those where nothing has been said about it
SAVED = ["compared", "moved:1", "checking", "gone"]
PACKING = ["copying", "comparing", "list"]
# From a trip that's sealed and still here
LEAVING = ["moving", "moved:3", "checking", "gone", "forgot", "passwords", "cleared", "traces", "removing", "erasing:4", "tidying", "sweeping", "away"]
UNPACKING = ["restoring", "restored-some", "restored", "placing", "placed:1", "placed:4", "passwords", "remembered", "accounts", "put-back", "tidying", "home"]
# The same once more where a step is written down right after files were moved or made
AGAIN = ["compared", "moving", "moved:1", "gone", "passwords", "traces", "tidying", "placing", "placed:1", "placed:4", "home", "placed:6"]


def run(*args, **more):
    return subprocess.run([str(a) for a in args], check=True, stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True, **more).stdout


class Place:
    """One computer and its drives: images, and where they're mounted."""

    def __init__(self, folder, uid, gid):
        self.folder, self.uid, self.gid, self.second = folder, uid, gid, False
        self.images = [d for d in ("computer", "blue", "green") if os.path.exists(f"{folder}/{d}.img")]
        self.home, self.world = f"{TOP}/computer/home/ana", f"{TOP}/computer/world"
        self.base = self.home + "/.local/share/zirah/travel"
        self.stores = [f"{TOP}/{d}/Zirah Travel/trip1" for d in ("blue", "green")]

    def mount(self):
        for d in self.images:
            os.makedirs(f"{TOP}/{d}", exist_ok=True)
            run("mount", "-o", "loop", f"{self.folder}/{d}.img", f"{TOP}/{d}")

    def unmount(self):
        for d in self.images:
            for _ in range(100):                # (a restic that was on its way out)
                r = subprocess.run(["umount", f"{TOP}/{d}"], capture_output=True, text=True)
                if r.returncode == 0:
                    break
                time.sleep(0.05)
            else:
                raise RuntimeError(r.stderr)

    def cut(self, how, between=None):
        for d in self.images:
            try:
                fd = os.open(f"{TOP}/{d}", os.O_RDONLY)
            except OSError:                     # (a bad disk: the file system gave up by itself)
                continue
            fcntl.ioctl(fd, SHUTDOWN, struct.pack("I", how))
            os.close(fd)
        self.unmount()
        if between:
            between()
        self.mount()

    def trial(self, program, op, kill=""):
        env = {"PATH": "/usr/bin:/bin", "LC_ALL": "C.UTF-8", "ZIRAH_TRAVEL_KILL_AT": kill}
        store = self.stores[0]
        if self.second:
            env["ZIRAH_TRAVEL_SECOND"] = self.stores[1]
            if op == "unpack":
                store = self.stores[1]          # is the other drive's copy whole too?
        p = subprocess.run([program, op, self.home, self.base, self.world, store, PASSWORD] + ITEMS, env=env, stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                           user=self.uid, group=self.gid, extra_groups=[], timeout=100)
        if p.returncode < 0:
            return None                         # killed
        lines = p.stdout.decode().strip().split("\n")
        return json.loads(lines[-1]) if lines[-1] else {"ok": False, "words": p.stderr.decode()}

    def phase(self):
        try:
            with open(self.base + "/job.json", "rb") as f:
                job = json.loads(f.read())
            return job["phase"], job["step"]
        except FileNotFoundError:
            return "", ""

    # ---- what's in it ----

    def make(self):
        """The same kinds of files as tst_travel.cpp's World."""
        r = random.Random(7)

        def put(name, data, mode=0o644, when=0):
            path = os.path.join(os.fsencode(self.home), name if isinstance(name, bytes) else os.fsencode(name))
            os.makedirs(os.path.dirname(path), exist_ok=True)
            with open(path, "wb") as f:
                f.write(data)
            os.chmod(path, mode)
            if when:
                os.utime(path, ns=(when * 10**9, when * 10**9 + 123456789))

        put("Work/plan.txt", b"Plan A\n", when=1600000000)
        put("Work/empty", b"")
        put("Work/deep/er/one.bin", r.randbytes(3 * 1024 * 1024 + 17), when=1600000000)
        put("Work/read only.txt", b"only reading", 0o400, 1600000000)
        put(b"Work/bad\xff name\nwith a line.txt", b"odd", 0o640)
        put("Work/\u062e\u0644\u0627\u0635\u06c1.txt", "\u0633\u0644\u0627\u0645".encode())
        put("Work/run.sh", b"#!/bin/sh\n", 0o755)
        put("Work/tagged.txt", b"red")
        os.setxattr(self.home + "/Work/tagged.txt", "user.xdg.tags", b"red,blue")
        os.symlink("plan.txt", self.home + "/Work/link")
        os.symlink("/nowhere at all", self.home + "/Work/broken")
        put("Work/twin a", r.randbytes(70000), when=1600000000)
        os.link(self.home + "/Work/twin a", self.home + "/Work/twin b")
        os.makedirs(self.home + "/Work/empty folder")
        os.chmod(self.home + "/Work/empty folder", 0o750)
        with open(self.home + "/Work/holes", "wb") as f:
            f.write(b"start")
            f.seek(5 * 1024 * 1024)
            f.write(b"end")
        put("Work/locked/in.txt", b"in a folder nobody writes to", 0o444)
        os.chmod(self.home + "/Work/locked", 0o555)
        put("Pictures/Family/a.jpg", r.randbytes(200000))
        put("Pictures/2026/b.jpg", r.randbytes(1000))
        put("Documents/letter.txt", b"Dear all")
        os.chmod(self.home + "/Documents", 0o711)
        put(".config/zirah/clouds/drives.json", b"{}", 0o600)
        put("Trips/plan.txt", b"stays here")
        os.makedirs(self.world)
        for name, what in (("keyring", {"bank": "b", "train": "t", "shop": "s", "work": "w", "old": "o"}), ("traces", {"recent": ["Work/plan.txt"]})):
            with open(f"{self.world}/{name}.json", "w") as f:
                json.dump(what, f)

    def picture(self):
        """Everything that has to be the same before and after."""
        out = {}
        top = os.fsencode(self.home)

        def one(path):
            s = os.lstat(path)
            name = os.path.relpath(path, top).decode("utf-8", "backslashreplace")
            if stat.S_ISLNK(s.st_mode):
                out[name] = "link to " + os.fsdecode(os.readlink(path))
                return
            what = [oct(s.st_mode)] + [f"{n}={os.getxattr(path, n)!r}" for n in os.listxattr(path) if n.startswith("user.")]
            if stat.S_ISREG(s.st_mode):
                with open(path, "rb") as f:
                    what += [s.st_mtime_ns, s.st_size, hashlib.file_digest(f, "sha256").hexdigest()]
            out[name] = " ".join(map(str, what))
            if stat.S_ISDIR(s.st_mode):
                for n in sorted(os.listdir(path)):
                    if path != top or n != b".local":
                        one(os.path.join(path, n))

        one(top)
        for n in ("keyring", "traces"):
            try:
                with open(f"{self.world}/{n}.json") as f:
                    out["the world's " + n] = json.dumps(json.load(f), sort_keys=True)
            except FileNotFoundError:
                pass
            except ValueError:
                out["the world's " + n] = f"not whole ({os.path.getsize(f'{self.world}/{n}.json')} bytes)"
        return out


def difference(was, now):
    out = []
    for n in sorted(was.keys() | now.keys()):
        if was.get(n) != now.get(n):
            out.append(f"{n}: was [{was.get(n, 'not there')}], is [{now.get(n, 'not there')}]")
    return out


def own_mounts():
    os.unshare(os.CLONE_NEWNS)
    run("mount", "--make-rprivate", "/")


# ---- one point, in a process of its own ----------------------------------------------------------------


class Wrong(Exception):
    pass


def check_away(p, was):
    now = p.picture()
    left = [n for n in now if n.startswith(("Work", "Pictures/Family", "Documents/", ".config/zirah/clouds"))]
    if left:
        raise Wrong("away, but still here: " + left[0])
    if now.get("the world's keyring") != '{"bank": "b", "train": "t"}' or "the world's traces" in now:
        raise Wrong("away, but the world has " + now.get("the world's keyring", "no keyring") + now.get("the world's traces", ""))
    if "Documents" not in now:
        raise Wrong("away, and the empty Documents folder isn't there")
    for n in ("Trips/plan.txt", "Pictures/2026/b.jpg"):
        if now.get(n) != was[n]:
            raise Wrong(n + " changed, and it wasn't packed")


def check_home(p, was):
    d = difference(was, p.picture())
    if d:
        raise Wrong(f"{len(d)} differ: " + "; ".join(d[:2]))
    left = [n for n in os.listdir(p.base) if n != "job.json"]
    if left:
        raise Wrong("home, but still in the trip's folder: " + left[0])


def until(p, program, want, ops):
    """Carried on until the trip says `want`."""
    last = None
    for _ in range(4):
        phase = p.phase()[0]
        if phase == want:
            return
        last = p.trial(program, ops(phase))
    if p.phase()[0] != want:
        raise Wrong(f"it doesn't go on from {p.phase()}: {last and last['words']}" + "".join("; " + d for d in difference(p.was, p.picture())[:1] if want == "home"))


def pack_op(phase):
    return "pack" if phase in ("", "packing") else "goon"


def point(case, program, folder, uid, gid):
    p = Place(folder, uid, gid)
    own_mounts()
    if case["kind"] == "bad disk":
        return bad_disk(p, program, case)
    p.mount()
    how, p.second = case["how"], case.get("second", False)
    try:
        with open(folder + "/was.json") as f:
            p.was = was = json.load(f)
        if case["kind"] in ("pack", "pack, just saved", "leave"):
            if case["kind"] == "pack, just saved":
                as_person(p, f"open({p.home + '/Work/just saved.bin'!r}, 'wb').write(b'just saved ' * 30000)")
                p.was = was = p.picture()
            if p.trial(program, "goon" if case["kind"] == "leave" else "pack", case["point"]) is not None:
                raise Wrong("it never came to this point")
            p.cut(how)
            until(p, program, "away", pack_op)
            check_away(p, was)
        else:
            if case["kind"] == "unpack, files already there":
                # What's already at home stays, and the one from the drive goes: is the one that stays on the disk?
                as_person(p, "import os, random; r = random.Random(7); h = %r; os.makedirs(h + '/Work/deep/er'); n = h + '/Work/deep/er/one.bin'\n"
                             "open(n, 'wb').write(r.randbytes(3 * 1024 * 1024 + 17)); os.utime(n, ns=(1600000000 * 10**9, 1600000000 * 10**9 + 123456789))" % p.home)
            if p.trial(program, "unpack", case["point"]) is not None:
                raise Wrong("it never came to this point")
            p.cut(how)
        until(p, program, "home", lambda phase: "unpack")
        check_home(p, was)
    finally:
        p.unmount()


def as_person(p, code):
    subprocess.run([sys.executable, "-I", "-c", "import os; os.umask(0o022)\n" + code], check=True, user=p.uid, group=p.gid, extra_groups=[])


def bad_disk(p, program, case):
    """A disk that says yes to everything and then can't write it (a dying one, or a stick sold as bigger than it is)."""
    with open(p.folder + "/was.json") as f:
        p.was = was = json.load(f)
    small = TOP + "/small"
    os.makedirs(small, exist_ok=True)
    which = case["disk"]
    image = f"{p.folder}/{which}.img"
    # Its own list has room already: it's the files that don't fit
    extents = run("debugfs", "-R", "stat <8>", image).split("EXTENTS:")[1]
    run("mount", "-t", "tmpfs", "-o", "size=1g", "tmpfs", small)
    run("cp", "--sparse=always", image, small + "/disk.img")
    with open(small + "/disk.img", "r+b") as f:
        for m in re.finditer(r"\(\d+(?:-\d+)?\):(\d+)(?:-(\d+))?", extents):
            first, last = int(m[1]), int(m[2] or m[1])
            block = struct.unpack("<I", os.pread(f.fileno(), 4, 1024 + 24))[0]
            size = 1024 << block
            for b in range(first, last + 1):
                os.pwrite(f.fileno(), os.pread(f.fileno(), size, b * size), b * size)
    os.unlink(image)
    os.symlink(small + "/disk.img", image)
    used = os.stat(small + "/disk.img").st_blocks * 512
    run("mount", "-o", f"remount,size={used // 1024 + 800}k", small)
    p.mount()
    try:
        o = p.trial(program, case["op"])
        # Another disk, with what the bad one really had
        p.cut(NOLOG, lambda: run("mount", "-o", "remount,size=1g", small))
        if o["ok"]:
            raise Wrong(f"it says all is well ({p.phase()}): " + "; ".join(difference(was, p.picture())[:1]))
        if case["op"] == "unpack" and os.path.exists(p.home + "/Work"):
            raise Wrong(f"put in their places, and the disk never got them ({p.phase()}): " + "; ".join(difference(was, p.picture())[:1]))
        if case["op"] == "pack":
            d = difference(was, p.picture())
            if d:
                raise Wrong("something left this computer: " + d[0])
            until(p, program, "away", pack_op)
            check_away(p, was)
        until(p, program, "home", lambda phase: "unpack")
        check_home(p, was)
        return o["words"]
    finally:
        p.unmount()


# ---- all of them ----------------------------------------------------------------------------------------


def cases():
    for how in (NOLOG, LOG):
        for kind, points in (("pack", PACKING), ("pack, just saved", SAVED), ("leave", LEAVING), ("unpack", UNPACKING), ("unpack, files already there", ["placed:6", "passwords"])):
            for at in points:
                if how == NOLOG or at in AGAIN:
                    yield {"kind": kind, "point": at, "how": how}
    yield {"kind": "pack", "point": "second:3", "how": NOLOG, "second": True}
    yield {"kind": "pack, just saved", "point": "compared", "how": LOG, "second": True}
    yield {"kind": "bad disk", "op": "unpack", "disk": "computer", "how": NOLOG}
    yield {"kind": "bad disk", "op": "pack", "disk": "blue", "how": NOLOG}


def name_of(c):
    if c["kind"] == "bad disk":
        return f"a disk that can't write, {c['op']}ing"
    return f"{c['kind']}: {c['point']}{' (two drives)' if c.get('second') else ''}, {HOW[c['how']]}"


def main():
    a = argparse.ArgumentParser()
    a.add_argument("--trial", default="/var/tmp/ferrix-dev/travel/zirah-travel-trial")
    a.add_argument("--only", default="")
    a.add_argument("--jobs", type=int, default=8)
    a.add_argument("--list", action="store_true")
    a.add_argument("--case", help=argparse.SUPPRESS)
    a.add_argument("--folder", help=argparse.SUPPRESS)
    a = a.parse_args()
    uid, gid = int(os.environ.get("SUDO_UID", 65534)), int(os.environ.get("SUDO_GID", 65534))
    if a.case:
        try:
            print("ok " + str(point(json.loads(a.case), a.trial, a.folder, uid, gid) or ""))
        except Wrong as e:
            print("WRONG " + str(e).replace("\n", " ")[:600])
        return 0
    todo = [c for c in cases() if a.only in name_of(c)]
    if a.list:
        print("\n".join(name_of(c) for c in todo))
        return 0
    if os.geteuid() != 0:
        print("power-cut: needs root (sudo)")
        return 2
    if not os.path.exists("/usr/bin/restic"):
        print("power-cut: skipped, restic isn't here")
        return 0
    began = time.monotonic()
    own_mounts()
    os.makedirs(TOP, exist_ok=True)
    run("mount", "-t", "tmpfs", "-o", "mode=0755", "tmpfs", TOP)
    work = TOP + "/work"
    os.makedirs(work)

    def copy(source, into, *images):
        os.makedirs(f"{work}/{into}")
        for n in [i + ".img" for i in images] + ["was.json"]:
            run("cp", "--sparse=always", f"{work}/{source}/{n}", f"{work}/{into}/{n}")

    os.makedirs(work + "/fresh")
    for d in ("computer", "blue", "green"):
        with open(f"{work}/fresh/{d}.img", "wb") as f:
            f.truncate(600 * 1024 * 1024)
        run("mkfs.ext4", "-q", "-E", f"root_owner={uid}:{gid}", f"{work}/fresh/{d}.img")
    # The world, and one trip packed whole: each point of unpacking begins from a copy of it
    p = Place(work + "/fresh", uid, gid)
    p.mount()
    as_person(p, f"import sys; sys.path.insert(0, {os.path.dirname(os.path.abspath(__file__))!r}); sys.dont_write_bytecode = True\n"
                 f"import importlib; importlib.import_module('power-cut').Place('', 0, 0).make()")
    with open(work + "/fresh/was.json", "w") as f:
        json.dump(p.picture(), f)
    p.unmount()
    for source, into, op, kill in (("fresh", "sealed", "pack", "compared"), ("sealed", "away", "goon", "")):
        copy(source, into, "computer", "blue")
        p = Place(f"{work}/{into}", uid, gid)
        p.mount()
        o = p.trial(a.trial, op, kill)
        p.unmount()
        if o and not o["ok"]:
            print("power-cut: packing doesn't work at all:", o)
            return 2

    def one(n):
        c = todo[n]
        drives = ("computer", "blue") + (("green",) if c.get("second") else ())
        source = "sealed" if c["kind"] == "leave" else "fresh" if c["kind"].startswith("pack") or c.get("op") == "pack" else "away"
        copy(source, str(n), *drives)
        r = subprocess.run([sys.executable, __file__, "--trial", a.trial, "--case", json.dumps(c), "--folder", f"{work}/{n}"], capture_output=True, text=True)
        subprocess.run(["rm", "-rf", f"{work}/{n}"])
        said = r.stdout.strip().split("\n")[-1]
        return c, said if said.startswith(("ok", "WRONG")) else "BROKEN " + (r.stderr or r.stdout)[-600:]

    bad = 0
    with ThreadPoolExecutor(a.jobs) as pool:
        for c, said in pool.map(one, range(len(todo))):
            word, _, more = said.partition(" ")
            bad += word != "ok"
            print(f"{word:6} {name_of(c)}" + (f"\n       {more}" if more else ""), flush=True)
    run("umount", TOP)
    os.rmdir(TOP)
    print(f"power-cut: {len(todo) - bad} of {len(todo)} points hold, {time.monotonic() - began:.0f} s")
    return 1 if bad else 0


if __name__ == "__main__":
    sys.exit(main())
