#!/usr/bin/env python3
"""Zirah's stick images as a GitHub release carries them (docs/design.md,
"Release builds, keys and publishing"; what USB Maker reads and writes).

A release file must stay under 2 GiB, a whole image is about 6 GB: so the
image goes compressed, and in parts when even that is too big.

    image-pack.py pack RAW DIR VERSION ARCH BUILT [NAME [STAGE]]
        From 0.9.12 RAW is DIR/zirah_VERSION_ARCH.iso (scripts/iso-pack.py),
        which is the download: the description names it ("iso": name, size,
        SHA-256, and "urls", where else it is). A file of 2 GiB or more
        can't be a GitHub release file: then it's on the mirror only, and
        "urls" gives its address there. ZIRAH_MIRROR (the folder's address
        on the mirror, ending in /) names the mirror ("mirror"). For USB
        Makers before 0.3.0 the .raw.zst is made too, from the .iso's bytes
        (they're a stick image as they are), and "raw" names those bytes.
        DIR/zirah_VERSION_ARCH.raw.zst: RAW, zstd -10 --long=27 --check, one
        frame whose header carries the unpacked size. Over 2,000,000,000 bytes
        it is split into zirah_VERSION_ARCH.raw.zst.001, .002, … (each 1 GiB
        but the last) and the whole one goes. Then DIR/zirah_VERSION_ARCH.json
        names the raw image, the .zst and each part, with sizes and SHA-256.
        BUILT: when it was built, unix seconds. NAME: what it's called, as
        its os-release's PRETTY_NAME ("Zirah 0.9 Beta"; "Zirah VERSION"
        when not given); STAGE: beta or rc (scripts/release.conf), left out
        for a finished release. USB Maker shows the name.
    image-pack.py check DIR
        Every .json in DIR against the files there: names, sizes, SHA-256, the
        part sizes, the frame header (unpacked size, window no bigger than
        2^27), the parts unpacked again are the raw image, and every image
        of one version has the same name and stage; an .iso's size, SHA-256
        and addresses (https, on the mirror the description names, there
        when it's too big for GitHub), and that it is the raw image. Prints
        what it checked; exit 1 if anything doesn't hold.
"""
import hashlib, json, os, re, subprocess, sys, threading

LIMIT = 2_000_000_000      # larger than this: parts (GitHub: under 2 GiB a file)
GITHUB = 2 << 30           # a GitHub release file must be smaller: else on the mirror only
PART = 1 << 30             # every part but the last
# (smaller ones only for trying the parts out with a small file)
LIMIT = int(os.environ.get("ZIRAH_IMAGE_PACK_TEST_LIMIT", LIMIT))
PART = int(os.environ.get("ZIRAH_IMAGE_PACK_TEST_PART", PART))
WINDOW_LOG = 27            # --long=27; USB Maker decodes with at most this
CHUNK = 8 << 20
ARCHES = ("x86-64", "arm64")
STAGES = ("beta", "rc")


def sha256_file(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while b := f.read(CHUNK):
            h.update(b)
    return h.hexdigest()


def zstd():
    for p in ("/opt/homebrew/bin/zstd", "/usr/local/bin/zstd", "/usr/bin/zstd"):
        if os.access(p, os.X_OK):
            return p
    sys.exit("zstd isn't installed")


def frame_header(first):
    """(unpacked size or None, window log or None) from a zstd frame's start."""
    if len(first) < 6 or first[:4] != b"\x28\xb5\x2f\xfd":
        return None, None
    fhd = first[4]
    fcs_flag, single, did_flag = fhd >> 6, (fhd >> 5) & 1, fhd & 3
    pos = 5
    wlog = None
    if not single:
        wd = first[pos]
        wlog = 10 + (wd >> 3) + (1 if wd & 7 else 0)   # a mantissa makes it a bit more
        pos += 1
    pos += (0, 1, 2, 4)[did_flag]
    n = (1 if single else 0, 2, 4, 8)[fcs_flag]
    if n == 0:
        return None, wlog
    size = int.from_bytes(first[pos:pos + n], "little") + (256 if n == 2 else 0)
    if single:
        wlog = max(10, size.bit_length())
    return size, wlog


def pack(raw, out, version, arch, built, name="", stage=""):
    if arch not in ARCHES:
        sys.exit(f"ARCH: one of {', '.join(ARCHES)}")
    if not re.fullmatch(r"[0-9]+(\.[0-9]+)*", version):
        sys.exit("VERSION: digits and dots")
    name = name or f"Zirah {version}"
    if not re.fullmatch(r"Zirah [0-9][0-9.]*( Beta| RC)?", name):
        sys.exit("NAME: like Zirah 0.9 Beta")
    if stage and stage not in STAGES:
        sys.exit(f"STAGE: {' or '.join(STAGES)}, or nothing")
    base = f"zirah_{version}_{arch}.raw"
    zst = os.path.join(out, base + ".zst")
    iso_name = f"zirah_{version}_{arch}.iso"
    is_iso = raw.endswith(".iso")
    if is_iso and os.path.abspath(raw) != os.path.abspath(os.path.join(out, iso_name)):
        sys.exit(f"The .iso must be {os.path.join(out, iso_name)}")
    mirror = os.environ.get("ZIRAH_MIRROR", "")
    if mirror and not re.fullmatch(r"https://[A-Za-z0-9.-]+/[^\s]*/", mirror):
        sys.exit("ZIRAH_MIRROR: an https:// address of a folder, ending in /")
    for f in os.listdir(out):
        if f.startswith(base):
            os.remove(os.path.join(out, f))
    print(f"Compressing {os.path.basename(raw)} ({os.path.getsize(raw) / 1e9:.2f} GB)…", flush=True)
    subprocess.run([zstd(), "-q", "-f", "-10", f"--long={WINDOW_LOG}", "--check", "-T0", raw, "-o", zst], check=True)
    info = {"version": version, "arch": arch, "built": int(built), "name": name,
            **({"stage": stage} if stage else {}),
            "raw": {"name": base, "size": os.path.getsize(raw), "sha256": sha256_file(raw)},
            "zst": {"name": base + ".zst", "size": os.path.getsize(zst), "sha256": sha256_file(zst)},
            "parts": []}
    if is_iso:
        size = info["raw"]["size"]
        if size >= GITHUB and not mirror:
            sys.exit(f"{iso_name} is {size} bytes, too big for GitHub, and there's no mirror (ZIRAH_MIRROR)")
        info["iso"] = {"name": iso_name, "size": size, "sha256": info["raw"]["sha256"],
                       "urls": [mirror + iso_name] if size >= GITHUB else []}
    if mirror:
        info["mirror"] = mirror
    if info["zst"]["size"] > LIMIT:
        with open(zst, "rb") as f:
            n = 1
            while True:
                name = f"{base}.zst.{n:03d}"
                h, size = hashlib.sha256(), 0
                with open(os.path.join(out, name), "wb") as p:
                    while size < PART and (b := f.read(min(CHUNK, PART - size))):
                        p.write(b); h.update(b); size += len(b)
                if size == 0:
                    os.remove(os.path.join(out, name))
                    break
                info["parts"].append({"name": name, "size": size, "sha256": h.hexdigest()})
                n += 1
                if size < PART:
                    break
        os.remove(zst)
    with open(os.path.join(out, f"zirah_{version}_{arch}.json"), "w") as f:
        json.dump(info, f, indent=1)
        f.write("\n")
    what = f"{len(info['parts'])} parts" if info["parts"] else "one file"
    print(f"{base}.zst: {info['zst']['size'] / 1e9:.2f} GB ({what}) from {info['raw']['size'] / 1e9:.2f} GB")
    if is_iso:
        where = "on the mirror only (2 GiB or more)" if info["iso"]["urls"] else "on GitHub" + (" and the mirror" if mirror else "")
        print(f"{iso_name}: {info['iso']['size'] / 1e9:.2f} GB, {where}")


def check(d):
    bad = []
    names = sorted(os.listdir(d))
    jsons = [n for n in names if re.fullmatch(r"zirah_[0-9.]+_(x86-64|arm64)\.json", n)]
    if not jsons:
        bad.append("no zirah_<version>_<arch>.json")
    claimed = set(jsons)
    named = {}
    for jn in jsons:
        try:
            j = json.load(open(os.path.join(d, jn)))
            v, a = j["version"], j["arch"]
            base = f"zirah_{v}_{a}.raw"
            assert jn == f"zirah_{v}_{a}.json" and isinstance(j["built"], int)
            raw, z, parts = j["raw"], j["zst"], j["parts"]
            assert raw["name"] == base and z["name"] == base + ".zst" and isinstance(parts, list)
            name, stage = j.get("name", f"Zirah {v}"), j.get("stage", "")
            assert isinstance(name, str) and re.fullmatch(r"Zirah [0-9][0-9.]*( Beta| RC)?", name)
            assert stage in ("",) + STAGES and (" Beta" in name) == (stage == "beta") and (" RC" in name) == (stage == "rc")
        except (OSError, ValueError, KeyError, TypeError, AssertionError):
            bad.append(f"{jn}: not a Zirah image description")
            continue
        iso = j.get("iso")
        if iso is not None:
            try:
                assert isinstance(iso, dict) and iso["name"] == f"zirah_{v}_{a}.iso" and isinstance(iso["size"], int)
                assert re.fullmatch(r"[0-9a-f]{64}", iso["sha256"]) and isinstance(iso["urls"], list)
            except (KeyError, TypeError, AssertionError):
                bad.append(f"{jn}: its .iso entry isn't Zirah's")
                continue
            claimed.add(iso["name"])
            mirror = j.get("mirror", "")
            if mirror and not (isinstance(mirror, str) and re.fullmatch(r"https://[A-Za-z0-9.-]+/[^\s]*/", mirror)):
                bad.append(f"{jn}: its mirror ({mirror}) isn't an https:// folder")
            for u in iso["urls"]:
                if not (isinstance(u, str) and u.startswith("https://") and u.endswith("/" + iso["name"])):
                    bad.append(f"{jn}: {u} isn't an https:// address of {iso['name']}")
                elif not mirror or not u.startswith(mirror):
                    bad.append(f"{jn}: {u} isn't on the mirror the description names")
            if iso["size"] >= GITHUB and not iso["urls"]:
                bad.append(f"{iso['name']}: {iso['size']} bytes, too big for GitHub, and no other address")
            if iso["size"] < GITHUB and iso["urls"]:
                bad.append(f"{iso['name']}: small enough for GitHub, yet only elsewhere")
            if (iso["size"], iso["sha256"]) != (raw["size"], raw["sha256"]):
                bad.append(f"{jn}: the .iso isn't the raw image the .zst unpacks to")
            path = os.path.join(d, iso["name"])
            if not os.path.isfile(path):
                bad.append(f"{iso['name']} is missing")
            elif os.path.getsize(path) != iso["size"] or sha256_file(path) != iso["sha256"]:
                bad.append(f"{iso['name']}: its size or SHA-256 isn't the listed one")
            else:
                print(f"  {iso['name']}: {iso['size'] / 1e9:.2f} GB, " + ("on the mirror only" if iso["urls"] else "a release file"))
        if named.setdefault(v, (name, stage)) != (name, stage):
            bad.append(f"{jn}: {name}, but the other image of {v} is {named[v][0]}")
        print(f"  {base} ({name}): {raw['size'] / 1e9:.2f} GB, as {z['size'] / 1e9:.2f} GB", end="")
        if parts:
            print(f" in {len(parts)} parts")
            files = []
            for i, p in enumerate(parts, 1):
                if p.get("name") != f"{base}.zst.{i:03d}":
                    bad.append(f"{jn}: part {i} is named {p.get('name')}")
                    break
                last = i == len(parts)
                if (not last and p["size"] != PART) or (last and not 0 < p["size"] <= PART):
                    bad.append(f"{p['name']}: {p['size']} bytes")
                files.append(p)
            if z["size"] <= LIMIT:
                bad.append(f"{jn}: split, though {z['size']} bytes fit in one file")
            if os.path.exists(os.path.join(d, z["name"])):
                bad.append(f"{z['name']} is there as well as its parts")
            if sum(p["size"] for p in parts) != z["size"]:
                bad.append(f"{jn}: the parts don't add up to the .zst's size")
        else:
            print()
            files = [z]
            if z["size"] > LIMIT:
                bad.append(f"{z['name']}: {z['size']} bytes, over {LIMIT}: it must be split")
        whole = hashlib.sha256()
        first = b""
        for p in files:
            path = os.path.join(d, p["name"])
            claimed.add(p["name"])
            if not os.path.isfile(path):
                bad.append(f"{p['name']} is missing")
                continue
            if os.path.getsize(path) != p["size"]:
                bad.append(f"{p['name']}: {os.path.getsize(path)} bytes, the list says {p['size']}")
            h = hashlib.sha256()
            with open(path, "rb") as f:
                while b := f.read(CHUNK):
                    h.update(b); whole.update(b)
                    if len(first) < 32:
                        first += b[:32]
            if h.hexdigest() != p["sha256"]:
                bad.append(f"{p['name']}: its SHA-256 isn't the listed one")
        if bad:
            continue
        if parts and whole.hexdigest() != z["sha256"]:
            bad.append(f"{jn}: the parts together aren't the listed .zst")
        size, wlog = frame_header(first)
        if size != raw["size"]:
            bad.append(f"{z['name']}: its frame header says {size} bytes unpacked, the list says {raw['size']}")
        if wlog is None or wlog > WINDOW_LOG:
            bad.append(f"{z['name']}: its window (2^{wlog}) is bigger than 2^{WINDOW_LOG}")
        # Unpacked again, it must be the raw image
        dec = subprocess.Popen([zstd(), "-dc", "-q", f"--long={WINDOW_LOG}"], stdin=subprocess.PIPE, stdout=subprocess.PIPE)
        def feed():
            try:
                for p in files:
                    with open(os.path.join(d, p["name"]), "rb") as f:
                        while b := f.read(CHUNK):
                            dec.stdin.write(b)
            except BrokenPipeError:
                pass
            finally:
                dec.stdin.close()
        t = threading.Thread(target=feed); t.start()
        h, n = hashlib.sha256(), 0
        while b := dec.stdout.read(CHUNK):
            h.update(b); n += len(b)
        t.join()
        if dec.wait() != 0:
            bad.append(f"{z['name']}: zstd couldn't unpack it")
        elif n != raw["size"] or h.hexdigest() != raw["sha256"]:
            bad.append(f"{z['name']}: unpacked, it isn't the listed raw image")
        else:
            print(f"    unpacks to the raw image ({raw['sha256'][:16]}…), window 2^{wlog}")
    for n in names:
        if n.startswith("zirah_") and n not in claimed:
            bad.append(f"{n}: no description names it")
    for b in bad:
        print(f"  REFUSED: {b}", file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if 6 <= len(a) <= 8 and a[0] == "pack":
        pack(*a[1:])
    elif len(a) == 2 and a[0] == "check":
        sys.exit(check(a[1]))
    else:
        sys.exit(__doc__)
