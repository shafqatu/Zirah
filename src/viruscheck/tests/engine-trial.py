#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Hands files to zirah-virus-engine as Zirah does, and prints what it says.

    engine-trial.py ENGINE LIST FILE...        starts ENGINE with the list in the folder LIST
    engine-trial.py --socket PATH FILE...      asks the one behind systemd's socket
    FILE:PASSWORD                              unlocks that archive

Exits 1 when the engine ends early. (Not part of `make tests`: it needs the list.)
"""
import os, socket, subprocess, sys, time

args = sys.argv[1:]
if args[0] == "--socket":
    s = socket.socket(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    s.connect(args[1])
    files = args[2:]
else:
    s, other = socket.socketpair(socket.AF_UNIX, socket.SOCK_SEQPACKET)
    subprocess.Popen([args[0], "--fd", str(other.fileno()), "--list", args[1]], pass_fds=[other.fileno()])
    other.close()
    files = args[2:]
s.settimeout(700)
t0, names, left, ready = time.time(), {}, len(files), False
while left or not ready:
    try:
        m = s.recv(4096).decode(errors="replace")
    except OSError as e:
        print("the connection broke:", e); sys.exit(1)
    if not m:
        print("it ended early"); sys.exit(1)
    head, _, rest = m.partition("\n")
    w = head.split(" ")
    if w[0] in ("hello", "failed", "ready") or w[0] == "inside":
        print(f"{time.time() - t0:6.2f}", head)
    if w[0] == "failed":
        sys.exit(1)
    if w[0] == "ready":
        ready = True
        t0 = time.time()
        for i, f in enumerate(files, 1):
            path, _, password = f.partition(":")
            names[str(i)] = path
            fd = os.open(path, os.O_RDONLY)
            head = f"unlock {i}\n{password}" if password else f"file {i}"
            socket.send_fds(s, [head.encode()], [fd])
            os.close(fd)
    if w[0] == "done":
        left -= 1
        print(f"{time.time() - t0:6.2f} {w[2]:8} {int(w[3]):12,}  {os.path.basename(names[w[1]])}  {rest}")
