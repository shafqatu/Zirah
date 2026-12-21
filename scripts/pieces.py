#!/usr/bin/env python3
"""Zirah's piece lists: smaller updates (docs/design.md, "Smaller updates").

Beside each plain image an update set carries (/usr, the start file, each
system add-on), a list of the fingerprints of its 4 KiB pieces. A computer
looks each one up in what it already has (both copies of Zirah, the start
files on its ESP, the add-ons it has) and downloads only the missing pieces,
as byte ranges of the plain image. The list is named in the doubly signed
SHA256SUMS like every other file; zirah-updated reads it (src/updated/pieces.cpp).

    pieces.py make [--trim] FILE [OUT]
                                   FILE.pieces (or OUT): the list for FILE; with
                                   --trim, FILE loses its zeros at the end first
                                   (a /usr partition is 4 GiB, its erofs about
                                   1.5 GB): the list and the file published stop
                                   at the last piece that isn't all zeros, and the
                                   list says how long the whole file is
    pieces.py sizes DIR            DIR/zirah-sizes.json: what each version (and
                                   add-on) in a channel folder costs to download
                                   from each earlier one there
    pieces.py check DIR            every list in DIR matches its plain file, and
                                   every plain file is its .xz uncompressed; every
                                   add-on's .json has its image's .xz there, and
                                   every add-on file belongs to a .json
    pieces.py carry DIR VERSION STONE SMALL
                                   VERSION's add-ons in a channel folder (just
                                   added): one that came out byte for byte the
                                   same as the version before's (its .json's
                                   rawSha256, made with the same compatibility
                                   level) is carried over: its .json names the
                                   earlier files ("image") and its own go. Never
                                   for STONE or older (scripts/release.conf's
                                   SteppingStone). Add-ons whose .xz is under
                                   SMALL bytes keep only the .xz (no plain image
                                   and piece list: pieces aren't worth it)
    pieces.py withdraw DIR VERSION take VERSION and its add-ons out of the folder,
                                   but not add-on files a later version's .json
                                   still names as its image
    pieces.py keep DIR N STONE     withdraw every version but the N newest and STONE
    pieces.py tidy DIR             take out add-on files no .json names
    pieces.py compare OLD[,OLD2] NEW
                                   how much of NEW a computer holding OLD (and
                                   OLD2) downloads: for checking that two builds
                                   of the same sources come out the same
    pieces.py cost NEW.pieces OLD.pieces…
                                   bytes zirah-updated downloads of NEW with
                                   OLD's pieces (as zirah-sizes.json counts)

The list (all numbers little-endian):
    8 bytes   "FXPIECES"
    u8        format, 2
    u8        fingerprint length, 16
    u16       0
    u32       piece size, 4096
    u64       the size of the file listed (the file as published)
    u64       the whole file's size: from the size above to this, zeros
              (the computer adds them back before the file is written)
    32 bytes  the SHA-256 of the file listed
    then one fingerprint per piece: the first 16 bytes of the piece's SHA-256
    (the last piece may be shorter than 4096 bytes: its own bytes are hashed)
Format 1 (read, no longer made) has no whole-file size: 56 bytes of header.
"""
import hashlib
import json
import os
import re
import struct
import subprocess
import sys

MAGIC = b"FXPIECES"
PIECE = 4096
FP = 16
HEAD1 = struct.Struct("<8sBBHIQ32s")   # 56 bytes (format 1)
HEAD = struct.Struct("<8sBBHIQQ32s")   # 64 bytes (format 2)


def zero_end(path):
    """Where the file's zeros at the end start, at a piece boundary."""
    size = os.path.getsize(path)
    end = (size + PIECE - 1) // PIECE * PIECE
    step = PIECE * 256
    with open(path, "rb") as f:
        while end > 0:
            start = max(0, end - step)
            f.seek(start)
            buf = f.read(end - start)
            stripped = buf.rstrip(b"\0")
            if stripped:
                last = start + len(stripped)          # the byte after the last non-zero one
                return min(size, (last + PIECE - 1) // PIECE * PIECE)
            end = start
    return 0


def fingerprints(path, limit=None):
    whole = hashlib.sha256()
    fps = bytearray()
    size = 0
    with open(path, "rb") as f:
        while limit is None or size < limit:
            want = PIECE * 2048 if limit is None else min(PIECE * 2048, limit - size)
            buf = f.read(want)
            if not buf:
                break
            whole.update(buf)
            size += len(buf)
            mv = memoryview(buf)
            for i in range(0, len(buf), PIECE):
                fps += hashlib.sha256(mv[i:i + PIECE]).digest()[:FP]
    return size, whole.digest(), bytes(fps)


def make(path, out=None, trim=False):
    out = out or path + ".pieces"
    total = os.path.getsize(path)
    if trim:
        keep = zero_end(path)
        if keep < total:
            os.truncate(path, keep)
    size, sha, fps = fingerprints(path)
    tmp = out + ".new"
    with open(tmp, "wb") as f:
        f.write(HEAD.pack(MAGIC, 2, FP, 0, PIECE, size, total, sha))
        f.write(fps)
    os.replace(tmp, out)
    return out


def read(path):
    """(size listed, its SHA-256, fingerprints, the whole file's size)"""
    with open(path, "rb") as f:
        data = f.read()
    fmt = data[8] if len(data) > 8 else 0
    if fmt == 1 and len(data) >= HEAD1.size:
        magic, fmt, fpl, _, piece, size, sha = HEAD1.unpack_from(data)
        total, head = size, HEAD1.size
    elif fmt == 2 and len(data) >= HEAD.size:
        magic, fmt, fpl, _, piece, size, total, sha = HEAD.unpack_from(data)
        head = HEAD.size
    else:
        raise ValueError(f"{path}: not a Zirah piece list")
    if magic != MAGIC or fpl != FP or piece != PIECE or total < size:
        raise ValueError(f"{path}: not a Zirah piece list")
    n = (size + PIECE - 1) // PIECE
    body = data[head:]
    if len(body) != n * FP:
        raise ValueError(f"{path}: {len(body) // FP} fingerprints for {n} pieces")
    return size, sha, [body[i:i + FP] for i in range(0, len(body), FP)], total


# How zirah-updated asks for what's missing (src/updated/pieces.cpp, planRuns):
# missing pieces at most JOIN apart come in one request, at most RUN_MAX a request
JOIN = 4
RUN_MAX = 1024


def missing(old_lists, new):
    """Bytes zirah-updated downloads of NEW when it has OLD's pieces: the
    pieces none of OLD's has, with the gaps it asks for along with them."""
    have = set()
    for o in old_lists:
        have.update(o[2])
    size, _, fps = new[:3]
    gone = [fp not in have for fp in fps]
    need, i, n = 0, 0, len(fps)
    while i < n:
        if not gone[i]:
            i += 1
            continue
        last, j = i, i + 1
        while j < n and j - i < RUN_MAX:
            if gone[j]:
                last = j
            elif j - last > JOIN:
                break
            j += 1
        need += min(size, (last + 1) * PIECE) - i * PIECE
        i = last + 1
    return need


# A channel folder's versions and add-ons, by what's in it
USR = re.compile(r"^zirah_(?P<v>[0-9.]+)\.usr-(?P<a>[a-z0-9_-]+?)\.(?P<u>[0-9a-fA-F-]+)\.raw$")
ADDON = re.compile(r"^addon-(?P<n>[a-z0-9-]+)_(?P<v>[0-9.]+)\.raw$")


def vkey(v):
    return [int(x) for x in v.split(".")]


ADDON_JSON = re.compile(r"^addon-(?P<n>[a-z0-9-]+)_(?P<v>[0-9.]+)\.json$")
ADDON_FILE = re.compile(r"^addon-(?P<n>[a-z0-9-]+)_(?P<v>[0-9.]+)\.raw(\.xz|\.pieces)?$")
VERSION = re.compile(r"^[0-9]+(\.[0-9]+)*$")


def addon_jsons(d, names=None):
    """{name: {version: its .json, with "image" always set}}"""
    out = {}
    for n in sorted(os.listdir(d)) if names is None else names:
        m = ADDON_JSON.match(n)
        if not m:
            continue
        with open(os.path.join(d, n)) as f:
            j = json.load(f)
        if not VERSION.match(str(j.get("image") or m.group("v"))):
            raise ValueError(f"{n}: its image isn't a version")
        j["image"] = str(j.get("image") or m.group("v"))
        out.setdefault(m.group("n"), {})[m.group("v")] = j
    return out


def write_json(path, j):
    with open(path + ".new", "w") as f:
        json.dump(j, f, separators=(",", ":"))
    os.replace(path + ".new", path)


def carry(d, version, stone, small):
    stone_k = vkey(stone) if stone else None
    jsons = addon_jsons(d)
    names = set(os.listdir(d))
    for name, vs in sorted(jsons.items()):
        j = vs.get(version)
        if j is None:
            continue
        own = f"addon-{name}_{version}.raw"
        earlier = sorted((v for v in vs if vkey(v) < vkey(version)), key=vkey)
        if earlier and (stone_k is None or vkey(version) > stone_k):
            pv = earlier[-1]
            pj = vs[pv]
            img = pj["image"]
            if (j.get("level") and pj.get("level") == j.get("level") and j.get("rawSha256")
                    and pj.get("rawSha256") == j["rawSha256"] and f"addon-{name}_{img}.raw.xz" in names):
                for ext in (".xz", "", ".pieces"):
                    if own + ext in names:
                        os.remove(os.path.join(d, own + ext))
                        names.discard(own + ext)
                j["image"] = img
                write_json(os.path.join(d, f"addon-{name}_{version}.json"), j)
                print(f"  {name}: the same as {pv}'s, carried over (files of {img})")
                continue
        if own + ".xz" in names and os.path.getsize(os.path.join(d, own + ".xz")) < small:
            for ext in ("", ".pieces"):
                if own + ext in names:
                    os.remove(os.path.join(d, own + ext))
                    names.discard(own + ext)


ZIRAH_FILE = re.compile(r"^zirah_(?P<v>[0-9]+(?:\.[0-9]+)*)\.[a-z]")


def withdraw(d, version):
    """VERSION's files out of D (none: only the rest), and every add-on file
    no .json left names (an earlier version's that only VERSION still used);
    not add-on files another version's .json names"""
    jsons = addon_jsons(d)
    used = {(name, j["image"]) for name, vs in jsons.items() for v, j in vs.items() if v != version}
    gone = 0
    for n in sorted(os.listdir(d)):
        m = ADDON_FILE.match(n)
        j = ADDON_JSON.match(n)
        f = ZIRAH_FILE.match(n)
        if (f and f.group("v") == version) or (j and j.group("v") == version) or (m and (m.group("n"), m.group("v")) not in used):
            os.remove(os.path.join(d, n))
            gone += 1
    return gone


def keep(d, n, stone):
    versions = sorted({m.group(1) for m in (re.match(r"^zirah_([0-9.]+)\.efi\.xz$", f) for f in os.listdir(d)) if m}, key=vkey)
    newest = set(versions[-n:]) if n > 0 else set()
    for v in versions:
        if v in newest or v == stone:
            continue
        withdraw(d, v)
        print(f"  {v} withdrawn (two releases are kept, and the stepping stone {stone})" if stone else f"  {v} withdrawn")


def sizes(d):
    names = sorted(os.listdir(d))
    size = lambda n: os.path.getsize(os.path.join(d, n))
    out = {"format": 1, "pieceSize": PIECE, "zirah": {}, "addons": {}}
    # Zirah itself: the whole download (every .xz, or /usr plain) and, from each earlier
    # version, the missing pieces of /usr and the start file plus what always
    # comes whole (the lists, the verity data and its signature)
    versions = {}
    for n in names:
        m = re.match(r"^zirah_([0-9.]+)\.efi\.xz$", n)
        if m:
            versions[m.group(1)] = {}
    lists = {}
    for v in versions:
        files = [n for n in names if n.startswith(f"zirah_{v}.")]
        whole = sum(size(n) for n in files if n.endswith(".xz"))
        usr = [n for n in files if USR.match(n) and n + ".pieces" in names]
        # (after the stepping stone /usr comes plain only: then the whole
        # download takes the plain file)
        if usr and usr[0] + ".xz" not in names:
            whole += size(usr[0])
        efi = f"zirah_{v}.efi"
        if usr and efi in names and efi + ".pieces" in names:
            extra = sum(size(n) for n in files if n.endswith(".pieces") or "-verity" in n and n.endswith(".xz"))
            lists[v] = (read(os.path.join(d, usr[0] + ".pieces")), read(os.path.join(d, efi + ".pieces")), extra)
        versions[v] = {"whole": whole}
    for v in versions:
        if v not in lists:
            continue
        frm = {}
        for f in versions:
            if f in lists and vkey(f) < vkey(v):
                usr_new, efi_new, extra = lists[v]
                frm[f] = missing([lists[f][0]], usr_new) + missing([lists[f][1]], efi_new) + extra
        versions[v]["from"] = frm
    out["zirah"] = versions
    # Add-ons: each version's (by its .json: its image's files, the version's
    # own or an earlier one's it was carried over from) from each earlier
    # version's; one with the same image costs nothing (zirah-updated gives
    # the file here a second name)
    for name, vs in addon_jsons(d, names).items():
        entry = {}
        for v, j in vs.items():
            base = f"addon-{name}_{j['image']}.raw"
            if base + ".xz" not in names:
                continue
            e = {"whole": size(base + ".xz")}
            frm = {}
            for f, fj in vs.items():
                if vkey(f) >= vkey(v):
                    continue
                fbase = f"addon-{name}_{fj['image']}.raw"
                if fj["image"] == j["image"]:
                    frm[f] = 0
                elif base + ".pieces" in names and fbase + ".pieces" in names:
                    frm[f] = missing([read(os.path.join(d, fbase + ".pieces"))], read(os.path.join(d, base + ".pieces"))) + size(base + ".pieces")
            if frm or base + ".pieces" in names:
                e["from"] = frm
            entry[v] = e
        out["addons"][name] = entry
    path = os.path.join(d, "zirah-sizes.json")
    with open(path + ".new", "w") as f:
        json.dump(out, f, separators=(",", ":"), sort_keys=True)
    os.replace(path + ".new", path)
    return path


def check(d):
    bad = 0
    names = sorted(os.listdir(d))
    for n in names:
        if not n.endswith(".pieces"):
            continue
        plain = n[: -len(".pieces")]
        p = os.path.join(d, plain)
        if not os.path.isfile(p):
            print(f"  REFUSED: {n} has no {plain} beside it", file=sys.stderr)
            bad = 1
            continue
        try:
            size, sha, fps, total = read(os.path.join(d, n))
        except ValueError as e:
            print(f"  REFUSED: {e}", file=sys.stderr)
            bad = 1
            continue
        if (os.path.getsize(p), sha, b"".join(fps)) != fingerprints(p):
            print(f"  REFUSED: {n} isn't {plain}'s piece list", file=sys.stderr)
            bad = 1
            continue
        # The plain image and the compressed one must be the same thing: the
        # plain one, then zeros up to the whole size the list gives
        xz = p + ".xz"
        if os.path.isfile(xz):
            h = hashlib.sha256()
            seen, zeros = 0, True
            with subprocess.Popen(["xz", "-dc", xz], stdout=subprocess.PIPE) as proc:
                for chunk in iter(lambda: proc.stdout.read(1 << 20), b""):
                    if seen < size:
                        h.update(chunk[: size - seen])
                    if seen + len(chunk) > size and chunk[max(0, size - seen):].strip(b"\0"):
                        zeros = False
                    seen += len(chunk)
            if proc.returncode != 0 or h.digest() != sha or seen != total or not zeros:
                print(f"  REFUSED: {plain} isn't {plain}.xz uncompressed", file=sys.stderr)
                bad = 1
                continue
        tail = f" (+{(total - size) / 1e6:.0f} MB of zeros)" if total > size else ""
        print(f"  {plain}: {len(fps)} pieces{tail}, list matches" + (", same as its .xz" if os.path.isfile(xz) else ""))
    for n in names:
        if (USR.match(n) or ADDON.match(n) or re.match(r"^zirah_[0-9.]+\.efi$", n)) and n + ".pieces" not in names:
            print(f"  REFUSED: {n} has no piece list", file=sys.stderr)
            bad = 1
    # Add-ons: each .json's image is there, and each file belongs to a .json
    try:
        jsons = addon_jsons(d, names)
    except (ValueError, OSError, json.JSONDecodeError) as e:
        print(f"  REFUSED: {e}", file=sys.stderr)
        return 1
    used = set()
    for name, vs in jsons.items():
        for v, j in vs.items():
            used.add((name, j["image"]))
            if f"addon-{name}_{j['image']}.raw.xz" not in names:
                print(f"  REFUSED: addon-{name}_{v}.json names {j['image']}'s files, which aren't there", file=sys.stderr)
                bad = 1
            elif j["image"] != v:
                print(f"  addon-{name}_{v}: carried over, the files of {j['image']}")
    for n in names:
        m = ADDON_FILE.match(n)
        if m and (m.group("n"), m.group("v")) not in used:
            print(f"  REFUSED: {n} belongs to no add-on's .json", file=sys.stderr)
            bad = 1
    return bad


def compare(olds, new):
    lists = []
    for o in olds.split(","):
        lists.append(read(o) if o.endswith(".pieces") else read(make(o, "/dev/shm/.cmp-old.pieces")))
    n = read(new) if new.endswith(".pieces") else read(make(new, "/dev/shm/.cmp-new.pieces"))
    need = missing(lists, n)
    print(f"{new}: {n[0] / 1e6:.0f} MB, {need / 1e6:.1f} MB to download ({100 * need / max(n[0], 1):.1f}%)")
    for f in ("/dev/shm/.cmp-old.pieces", "/dev/shm/.cmp-new.pieces"):
        if os.path.exists(f):
            os.remove(f)


def main(argv):
    if len(argv) >= 2 and argv[0] == "make":
        trim = argv[1] == "--trim"
        args = argv[2:] if trim else argv[1:]
        if not args:
            print(__doc__, file=sys.stderr)
            return 2
        print(make(args[0], args[1] if len(args) > 1 else None, trim))
    elif len(argv) == 2 and argv[0] == "sizes":
        print(sizes(argv[1]))
    elif len(argv) == 2 and argv[0] == "check":
        return check(argv[1])
    elif len(argv) == 5 and argv[0] == "carry":
        carry(argv[1], argv[2], argv[3], int(argv[4]))
    elif len(argv) == 3 and argv[0] == "withdraw":
        print(f"{withdraw(argv[1], argv[2])} files of {argv[2]} out")
    elif len(argv) == 2 and argv[0] == "tidy":
        print(f"{withdraw(argv[1], None)} add-on files no .json names out")
    elif len(argv) == 4 and argv[0] == "keep":
        keep(argv[1], int(argv[2]), argv[3])
    elif len(argv) == 3 and argv[0] == "compare":
        compare(argv[1], argv[2])
    elif len(argv) >= 3 and argv[0] == "cost":
        # cost NEW.pieces OLD.pieces…: bytes zirah-updated downloads of NEW
        print(missing([read(f) for f in argv[2:]], read(argv[1])))
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
