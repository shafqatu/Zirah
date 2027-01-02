#!/usr/bin/env python3
"""Has Debian published anything the released Zirah doesn't have yet?

Installed Zirah has no apt: a Debian fix reaches people only with the next
Zirah version. This compares the packages in the newest version in out/publish
(both chips, its add-ons too) with Debian 13 as it is now, and lists what's
missing, security fixes first; then the known holes Debian itself hasn't fixed
yet; then the parts whose version is set by hand.

  scripts/debian-check.py [VERSION]   the check (make debian-check); VERSION: a
                                      release build that isn't published yet
  scripts/debian-check.py --daily     the same, quietly: a Mac notification only
                                      when something matters (see daily())
  scripts/debian-check.py --daily-on  run --daily every morning (a LaunchAgent)
  scripts/debian-check.py --off       stop that

Where things come from:
- What Zirah has: the package database inside the release's image, read once
  in the build VM and kept in out/debian-check/packages/, so later checks need
  neither the VM nor the image. Add-ons: the list scripts/build-addon.sh leaves
  in out/<target>/packages/.
- What Debian has: the package lists of trixie, trixie-updates, trixie-security
  and trixie-backports, over https, each checked against the SHA-256 in its
  InRelease file. (This Mac has no gpgv, so InRelease's own signature isn't
  checked here. Nothing is installed from this; image builds check it.)
- Which security advisory (DSA) a fix belongs to: the Debian security team's
  list. A DSA counts even when the package lists don't show it, and the other
  way round.
- Holes without a fix: Debian's security tracker (every known hole, and where
  it's fixed), and CISA's list of those that attackers use already.
- What's built into Zirah's own Go programs: the packages their licence file
  names and the functions in the file itself, read from the image too. Go's own
  list of holes says which functions each one is in, so holes in parts of a
  library that aren't in the program are left out.
- What the firewall needs from each chip's kernel: nft_socket with its cgroupv2
  match, read from the image too (without it nftables.conf doesn't load).
Nothing about this computer or Zirah is sent: it only fetches public files.
"""
import concurrent.futures as cf
import datetime as dt
import functools
import gzip
import hashlib
import http.client
import io
import json
import lzma
import os
import plistlib
import re
import shutil
import subprocess
import sys
import threading
import time
import urllib.request
import zipfile
from email.utils import parsedate_to_datetime
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
WORK = Path(os.environ.get("ZIRAH_DEBIAN_CHECK_DIR", ROOT / "out/debian-check"))
VM = "ferrix-build"
ARCHES = {"arm64": "arm64", "x86-64": "amd64"}   # Zirah's name: Debian's
DEBIAN = "https://deb.debian.org/debian"
SECURITY = "https://deb.debian.org/debian-security"
SUITES = {"trixie": DEBIAN, "trixie-updates": DEBIAN, "trixie-security": SECURITY, "trixie-backports": DEBIAN}
# The image takes main and non-free-firmware; add-ons contrib and non-free too
COMPONENTS = ("main", "contrib", "non-free", "non-free-firmware")
DSA_LIST = "https://salsa.debian.org/security-tracker-team/security-tracker/-/raw/master/data/DSA/list"
TRACKER = "https://security-tracker.debian.org/tracker"
ATTACKED = "https://www.cisa.gov/sites/default/files/feeds/known_exploited_vulnerabilities.json"
GO_HOLES = "https://vuln.go.dev/vulndb.zip"

# A fix in one of these shouldn't wait for the weekly version: they face the
# network, guard the system, or open files that come from strangers
# (docs/design.md: "emergency rebuilds within about a day"). Source packages.
URGENT = {
    "the kernel": "linux",
    "the browser": "firefox-esr",
    "encryption and secure connections": "openssl gnutls28 nss libsodium libgcrypt20 p11-kit ca-certificates",
    "the base system": "systemd glibc dbus polkit-1 pam shadow util-linux sudo greetd shim shim-signed",
    "Wi-Fi, Bluetooth and the network": "iwd wpa bluez curl nghttp2 libssh libssh2 openssh avahi nftables wireguard-tools",
    "opens files from others": "poppler mupdf qpdf libarchive ffmpeg mpv libraw exiv2 tiff libwebp libjxl libheif "
                               "libpng1.6 libjpeg-turbo giflib librsvg freetype harfbuzz fontconfig tesseract taglib "
                               "libvpx dav1d aom opus flac libreoffice xz-utils zlib bzip2 unrar-nonfree clamav expat libxml2",
    "printing": "cups cups-filters",
    "walls between apps": "flatpak bubblewrap xdg-dbus-proxy xdg-desktop-portal podman crun runc apparmor qemu",
}
URGENT = {src: why for why, names in URGENT.items() for src in names.split()}

# Zirah's own rebuilds of a Debian package: Debian's newer one wins in the next
# image by itself, but it's the fat or Evolution-linked original until rebuilt
REBUILT = {"mupdf": "pkg-mupdf", "bluez": "pkg-obexd", "pipewire": "pkg-aac", "cage": "pkg-cage"}

# Holes somebody looked at and that can wait, with the reason. (Those our own
# patches close needn't be here: their numbers are read from src/*/fixes.)
LOOKED_AT = {
    "CVE-2026-135389": "pion dtls: only for a server that keeps sessions; Help from a friend keeps none",
    "CVE-2026-135390": "pion dtls: the same",
    "CVE-2026-135392": "pion dtls: a connection that isn't proved yet costs more memory; a visit has one try and ends",
    "CVE-2026-135393": "pion dtls: the same, with more work",
}


class Trouble(Exception):
    """Something the person has to know or do; shown as it is."""


# ---------- Debian's version numbers ----------

def _order(c):
    return -1 if c == "~" else 0 if c == "" else ord(c) if c.isalpha() else ord(c) + 256


def _compare_part(a, b):
    """dpkg's verrevcmp: text and numbers in turn; ~ sorts before everything."""
    i = j = 0
    while i < len(a) or j < len(b):
        while (i < len(a) and not a[i].isdigit()) or (j < len(b) and not b[j].isdigit()):
            x = _order(a[i]) if i < len(a) and not a[i].isdigit() else 0
            y = _order(b[j]) if j < len(b) and not b[j].isdigit() else 0
            if x != y:
                return -1 if x < y else 1
            i += 1
            j += 1
        m, n = i, j
        while i < len(a) and a[i].isdigit():
            i += 1
        while j < len(b) and b[j].isdigit():
            j += 1
        x, y = int(a[m:i] or 0), int(b[n:j] or 0)
        if x != y:
            return -1 if x < y else 1
    return 0


def compare(a, b):
    def split(v):
        epoch, colon, rest = v.partition(":")
        if not colon:
            epoch, rest = "0", v
        upstream, dash, revision = rest.rpartition("-")
        return (int(epoch), upstream, revision) if dash else (int(epoch), rest, "")
    (ea, ua, ra), (eb, ub, rb) = split(a), split(b)
    if ea != eb:
        return -1 if ea < eb else 1
    return _compare_part(ua, ub) or _compare_part(ra, rb)


newest = functools.partial(max, key=functools.cmp_to_key(compare))


# ---------- fetching ----------

TRICKLE = (20, 25_000)   # fewer bytes a second than this, for this many seconds: try another connection
LONGEST = 600            # the last try goes on however slow it is (a slow line), but no longer than this


def body(r, last):
    """What a server sends, unless it slows to a trickle: a timeout only counts silence."""
    data, start = bytearray(), time.monotonic()
    since, had = start, 0
    while piece := r.read1(1 << 16):
        data += piece
        now = time.monotonic()
        if last and now - start > LONGEST:
            raise TimeoutError(f"still not all here after {LONGEST // 60} minutes")
        if now - since >= TRICKLE[0]:
            if not last and len(data) - had < TRICKLE[1] * (now - since):
                raise TimeoutError("the download slowed to a trickle")
            since, had = now, len(data)
    if r.length:   # (read1 doesn't say so itself when it was cut off)
        raise http.client.IncompleteRead(bytes(data), r.length)
    return bytes(data)


def fetch(url, timeout=45, keep=None):
    """A file from the web. keep: a name to keep it by, then it's only fetched
    again when the server says it changed."""
    kept, tag = WORK / "lists" / f"{keep}", WORK / "lists" / f"{keep}.etag"
    headers = {"Accept-Encoding": "gzip"} if keep else {}
    if keep and kept.exists() and tag.exists():
        headers["If-None-Match"] = tag.read_text()
    for attempt in (1, 2, 3):
        try:
            with urllib.request.urlopen(urllib.request.Request(url, headers=headers), timeout=timeout) as r:
                data = body(r, last=attempt == 3)
                if r.headers.get("Content-Encoding") == "gzip":
                    data = gzip.decompress(data)
                if keep and r.headers.get("ETag"):
                    write(kept, data)
                    write(tag, r.headers["ETag"])
                return data
        except (OSError, http.client.HTTPException) as e:   # (cut off halfway is the second kind)
            if getattr(e, "code", None) == 304:
                os.utime(kept)   # (it's as good as new)
                return kept.read_bytes()
            error = e
            if getattr(e, "code", 500) < 500:   # (not found won't change by asking again)
                break
            time.sleep(attempt)
    raise Trouble(f"Couldn't get {url}: {error}")


def write(path, data):
    path.parent.mkdir(parents=True, exist_ok=True)
    # (its own name in each thread: two chips' lists can be the same file)
    tmp = path.with_name(f"{path.name}.{os.getpid()}-{threading.get_ident()}.tmp")
    tmp.write_bytes(data if isinstance(data, bytes) else data.encode())
    tmp.replace(path)


def stanzas(text):
    """(name, version, source, source version) of each package in a Packages file."""
    for block in text.split("\n\n"):
        f = dict(re.findall(r"^(Package|Version|Source): (.+)$", block, re.M))
        if "Package" in f and "Version" in f:
            yield f["Package"], f["Version"], *source_of(f["Package"], f["Version"], f.get("Source", ""))


def source_of(name, version, source):
    src, _, srcver = source.partition(" (")
    src, srcver = src or name, srcver.rstrip(")") or version
    # The signed kernel (linux-signed-arm64, 6.12.122+1) is the kernel (linux, 6.12.122-1)
    if src.startswith("linux-signed-"):
        src, srcver = "linux", version
    return src, srcver


def package_list(suite, part, sha256):
    """One Packages file as {name: [version, source, source version]}, kept by its checksum."""
    kept = WORK / "lists" / f"{sha256}.json"
    if kept.exists():
        kept.touch()
        return json.loads(kept.read_text())
    folder = part.rpartition("/")[0]
    raw = fetch(f"{SUITES[suite]}/dists/{suite}/{folder}/by-hash/SHA256/{sha256}", 120)
    if hashlib.sha256(raw).hexdigest() != sha256:
        raise Trouble(f"Debian's {suite} {part} doesn't match its checksum. Try again later.")
    found = {}
    for name, version, src, srcver in stanzas(lzma.decompress(raw).decode()):
        if name not in found or compare(version, found[name][0]) > 0:
            found[name] = [version, src, srcver]
    write(kept, json.dumps(found))
    return found


def debian_now(pool):
    """{Debian arch: {suite: {package: [version, source, source version]}}} and each suite's date."""
    releases = dict(zip(SUITES, pool.map(lambda s: fetch(f"{SUITES[s]}/dists/{s}/InRelease").decode(), SUITES)))
    jobs, dates = {}, {}
    for suite, text in releases.items():
        head = dict(re.findall(r"^([A-Z][A-Za-z-]+): (.+)$", text, re.M))
        if head.get("Codename") != suite:
            raise Trouble(f"Debian's {suite} list says it's {head.get('Codename')}.")
        dates[suite] = parsedate_to_datetime(head["Date"])
        until = head.get("Valid-Until")
        if until and parsedate_to_datetime(until) < dt.datetime.now(dt.timezone.utc):
            raise Trouble(f"Debian's {suite} list is out of date (it was good until {until}).")
        sums = {p: h for h, p in re.findall(r"^ ([0-9a-f]{64}) +\d+ (\S+)$", text, re.M)}
        for arch in ARCHES.values():
            for comp in COMPONENTS:
                part = f"{comp}/binary-{arch}/Packages.xz"
                if part in sums:
                    jobs[suite, arch, comp] = pool.submit(package_list, suite, part, sums[part])
            if (suite, arch, "main") not in jobs:
                raise Trouble(f"Debian's {suite} has no package list for {arch}.")
    now = {arch: {suite: {} for suite in SUITES} for arch in ARCHES.values()}
    for (suite, arch, _), job in jobs.items():
        now[arch][suite].update(job.result())
    # Lists not used for a month go
    for old in (WORK / "lists").glob("*.json"):
        if old.stat().st_mtime < time.time() - 30 * 86400:
            old.unlink()
    return now, dates


def kept_or_new(name, what, get):
    """(a list, a note when it isn't today's). One from the last three hours will
    do: running this twice is quick. An older one is better than none."""
    kept = WORK / "lists" / name
    if kept.exists() and time.time() - kept.stat().st_mtime < 3 * 3600:
        return kept.read_bytes(), ""
    try:
        return get(), ""
    except Trouble:
        if not kept.exists():
            return None, f"{what} couldn't be fetched"
        day = date(dt.datetime.fromtimestamp(kept.stat().st_mtime).astimezone().isoformat())
        return kept.read_bytes(), f"{what} couldn't be fetched; this uses the one from {day}."


def advisories():
    """{source: [(fixed version, DSA, date, number of CVEs)]} for trixie, and a
    note when that isn't today's list. Its server is slow and sometimes cuts
    off; security fixes are found from the package lists too, so an older list
    (or none) only leaves out names and links."""
    found, dsa = {}, None
    text, note = kept_or_new("DSA-list", "Debian's list of security advisories", lambda: fetch(DSA_LIST, 30, keep="DSA-list"))
    if text is None:
        return {}, note + ", so fixes are shown without their numbers."
    text = text.decode()
    for line in text.splitlines():
        if m := re.match(r"\[(\d+ \w+ \d+)\] (DSA-\S+) ", line):
            dsa = [m[2], m[1], 0]
        elif dsa and line.startswith("\t{"):
            dsa[2] = len(re.findall(r"CVE-", line))
        elif dsa and (m := re.match(r"\t\[trixie\] - (\S+) (\d\S*)", line)):
            found.setdefault(m[1], []).append((m[2], *dsa))
    if not found:
        raise Trouble("Debian's list of security advisories came back empty.")
    return found, note


# ---------- holes without a fix ----------

def open_holes():
    """{source: {CVE: {fixed, minor, about}}}: what the tracker knows to be open
    in trixie, and a note when that isn't today's list. fixed: the version of
    Debian's next release that has the fix, or "". minor: Debian's own word."""
    def get():
        try:
            everything = json.loads(fetch(f"{TRACKER}/data/json", 60, keep="tracker"))
        except ValueError as e:
            raise Trouble(f"Debian's list of holes can't be read: {e}")
        found = {}
        for source, cves in everything.items():
            for cve, hole in cves.items():
                here, next_ = (hole.get("releases", {}).get(r, {}) for r in ("trixie", "sid"))
                if here.get("status") != "open" or here.get("urgency") == "unimportant":
                    continue
                said = here.get("nodsa", "")
                found.setdefault(source, {})[cve] = {
                    "fixed": next_.get("fixed_version", "") if next_.get("status") == "resolved" else "",
                    "minor": "minor" in said.lower() or here.get("nodsa_reason") == "ignored",
                    "about": " ".join(hole.get("description", "").split())[:300]}
        if len(found) < 500 or "linux" not in found:   # (there are always thousands)
            raise Trouble("Debian's list of holes came back nearly empty.")
        data = json.dumps(found).encode()
        write(WORK / "lists/holes.json", data)
        return data
    data, note = kept_or_new("holes.json", "Debian's list of known holes", get)
    return (json.loads(data), note) if data else ({}, note + ", so they aren't shown.")


def first_seen(holes):
    """{"source CVE": when it was first on Debian's list}, 0 for those that were
    there when this check began. It's noted for every package, so a new Zirah
    with more in it doesn't make old holes look new."""
    kept, now = WORK / "holes-seen.json", time.time()
    try:
        seen = json.loads(kept.read_text())
    except (OSError, ValueError):
        seen = None
    if not holes:
        return seen or {}
    noted = {f"{source} {cve}" for source, cves in holes.items() for cve in cves}
    new = {k: 0 if seen is None else seen.get(k, now) for k in noted}
    if new != seen:
        write(kept, json.dumps(new))
    return new


def attacked():
    """The CVEs attackers are known to use (CISA's list), and a note when it isn't today's."""
    data, note = kept_or_new("attacked.json", "CISA's list of holes that attackers use", lambda: fetch(ATTACKED, keep="attacked.json"))
    if not data:
        return set(), note + "."
    return {v["cveID"] for v in json.loads(data)["vulnerabilities"]}, note


def go_places(cves):
    """{CVE: [(Go package, its functions)]} for those Go's own list knows, and a note."""
    data, note = kept_or_new("go-holes.zip", "Go's list of holes", lambda: fetch(GO_HOLES, keep="go-holes.zip"))
    if not data:
        return {}, note + ", so holes in parts our programs don't have are shown too."
    found = {}
    with zipfile.ZipFile(io.BytesIO(data)) as z:
        for entry in json.loads(z.read("index/vulns.json")):
            for cve in cves & set(entry.get("aliases", [])):
                hole = json.loads(z.read(f"ID/{entry['id']}.json"))
                found.setdefault(cve, []).extend(
                    (place["path"], place.get("symbols", []))
                    for a in hole.get("affected", []) for place in a.get("ecosystem_specific", {}).get("imports", []))
    return found, note


def in_program(source, places, functions):
    """Is a Go hole in this program? Yes when Go's list doesn't say where it is."""
    if not places:
        return True
    go_itself = re.match(r"golang-\d", source)
    for path, names in places:
        # (Go's own library carries copies of a few golang.org/x packages, under vendor/)
        if go_itself:
            path = f"vendor/{path}" if "." in path.split("/")[0] else path
        elif "." not in path.split("/")[0]:
            continue
        if any(f"{path}.{n}" in functions for n in names) if names else any(f.startswith(f"{path}.") for f in functions):
            return True
    return False


def unfixed(packages, holes, places=None, functions=None, settled=()):
    """What's open in these packages: {source: {have, holes: {CVE: hole}, minor, settled}}.
    With functions, the packages are what's built into a program: then nothing is
    minor because Debian says so. It can't know what our program does with it."""
    found = {}
    for source in {p["source"] for p in packages} & set(holes):
        have = min((p["source_version"] for p in packages if p["source"] == source), key=functools.cmp_to_key(compare))
        row = {"have": have, "holes": {}, "minor": set(), "settled": set()}
        for cve, hole in holes[source].items():
            # (from backports, or ours: it can have the fix already. "0": the next release never had the hole)
            if hole["fixed"] not in ("", "0") and compare(have, hole["fixed"]) >= 0:
                continue
            if functions is not None and not in_program(source, places.get(cve), functions):
                continue
            if cve in LOOKED_AT or cve in settled:
                row["settled"].add(cve)
            elif hole["minor"] and functions is None:
                row["minor"].add(cve)
            else:
                row["holes"][cve] = hole
        if row["holes"] or row["minor"] or row["settled"]:
            found[source] = row
    return found


# ---------- what Zirah has ----------

def release(version):
    """[(arch, target, version)] to check: the newest in out/publish, or this VERSION's build."""
    out = []
    for arch in ARCHES:
        v = version
        if not v:
            names = (ROOT / "out/publish" / arch).glob("*/zirah_*.json")
            versions = [m[1] for p in names if (m := re.fullmatch(r"zirah_([\d.]+)\.json", p.name))]
            if not versions:
                continue
            v = newest(versions)
        for target in (f"{arch}-sealed-hardware-release", f"{arch}-sealed-release"):
            kept = WORK / "packages" / f"{target}_{v}.json"
            if (ROOT / "out" / target / f"zirah_{v}.raw").exists() or kept.exists():
                out.append((arch, target, v))
                break
        else:
            if not version:
                raise Trouble(f"Zirah {v} for {arch} is in out/publish, but its image isn't in out/ any more, "
                              "and what's in it was never noted down.")
    if not out:
        raise Trouble(f"No release build of Zirah {version} in out/." if version else
                      "out/publish has no Zirah version to check.")
    return out


# Reads the package database out of images, in the VM: read-only, one loop
# device each, which goes by itself when it's unmounted
READ_STATUS = r"""
set -euo pipefail
image=$1
m=$(mktemp -d /run/zirah-debian-check.XXXXXX)
trap 'mountpoint -q "$m" && umount "$m"; rmdir "$m"' EXIT
read -r start size < <(sfdisk -J "$image" | python3 -I -c '
import json, sys
t = json.load(sys.stdin)["partitiontable"]
p = [p for p in t["partitions"] if p.get("name", "").startswith("zirah_") and not p["name"].endswith(("_verity", "_verity_sig"))]
s = t.get("sectorsize", 512)
print(p[0]["start"] * s, p[0]["size"] * s)')
mount -t erofs -o "ro,loop,offset=$start,sizelimit=$size" "$image" "$m"
cat "$m/share/factory/var/lib/dpkg/status"
# What's built into Zirah's own Go programs: the packages named in a program's
# licence file (src/friend/go/notices.sh), and the functions in the program
for words in "$m"/share/doc/zirah/*-licences.txt; do
    [ -e "$words" ] || continue
    program=zirah-$(basename "$words" -licences.txt)
    printf '\n%s %s\n' "$BUILT_IN" "$program"
    sed -nE 's/^======== (\S+) ========$/package \1/p' "$words"
    tr '\0' '\n' < "$m/libexec/zirah/$program" |
        LC_ALL=C sed -nE 's/^([a-z][A-Za-z0-9._/~-]*\.[][A-Za-z0-9_(*).,/{}-]+)$/function \1/p' | sort -u
done
# What the firewall needs from the kernel (mkosi.extra/etc/nftables.conf): the
# socket match with its cgroupv2 part (Zirah Remote's line is held to its scope
# by it). Without it nftables.conf doesn't load at all, the inbound wall
# included. The part is there only when the kernel has CONFIG_SOCK_CGROUP_DATA,
# and then the module has its function
printf '\n%s\n' "$FIREWALL"
for k in "$m"/lib/modules/*/; do
    [ -d "$k/kernel" ] || continue
    printf 'kernel %s\n' "$(basename "$k")"
    if grep -qs '/nft_socket\.ko' "$k/modules.builtin"; then printf 'nft_socket built-in\n'; continue; fi
    f=$(find "$k" -name 'nft_socket.ko*' -print -quit)
    [ -n "$f" ] || { printf 'nft_socket missing\n'; continue; }
    case $f in *.xz) open="xz -dc";; *.zst) open="zstd -dc";; *.gz) open="gzip -dc";; *) open=cat;; esac
    # (without its unpacker the module can't be looked into: said so, never "no-cgroupv2")
    command -v "${open%% *}" > /dev/null || { printf 'nft_socket unread %s\n' "${open%% *}"; continue; }
    if $open "$f" | LC_ALL=C grep -ac 'nft_sock_get_eval_cgroupv2' > /dev/null; then printf 'nft_socket cgroupv2\n'; else printf 'nft_socket no-cgroupv2\n'; fi
done
"""
BUILT_IN = "######## built into"
FIREWALL = "######## the firewall needs"


def own_fixes(target, version):
    """The holes that this version's own patches close (src/*/fixes/*.patch name them)."""
    info = ROOT / "out" / target / "BUILD-INFO"
    info = info.read_text() if info.exists() else ""
    built = re.search(r"^source: commit ([0-9a-f]+)", info, re.M) if f"Zirah {version} " in info else None
    for commit in (f"v{version}", built and built[1], "HEAD"):
        if commit:
            r = subprocess.run(["git", "-C", str(ROOT), "grep", "-hoE", "CVE-[0-9]+-[0-9]+", commit, "--", "src/*/fixes/*.patch"],
                               capture_output=True, text=True)
            if r.returncode in (0, 1):   # (1: none. Anything else: no such commit)
                return sorted(set(r.stdout.split()))
    return []


def image_contents(target, version):
    """{packages, programs: {name: {packages, functions}}}, from out/debian-check/packages/
    or, the first time, from the image. programs is missing from older notes."""
    kept = WORK / "packages" / f"{target}_{version}.json"
    image = ROOT / "out" / target / f"zirah_{version}.raw"
    stamp = [image.stat().st_size, int(image.stat().st_mtime)] if image.exists() else None
    known = None
    if kept.exists():
        data = json.loads(kept.read_text())
        if stamp in (None, data["image"]):   # (a version can be built again before it's published)
            if ("programs" in data and "firewall" in data) or not stamp:
                return data
            known = data
    limactl = shutil.which("limactl")
    running = limactl and subprocess.run([limactl, "list", VM, "--format", "{{.Status}}"], capture_output=True, text=True).stdout.strip() == "Running"
    if not running and known:
        return known
    if not running:
        raise Trouble(f"What's in Zirah {version} isn't noted down yet, and reading its image needs the build VM: "
                      "make vm-start, then make debian-check once.")
    r = subprocess.run([limactl, "shell", "--workdir", "/", VM, "--", "sudo", "env", f"BUILT_IN={BUILT_IN}", f"FIREWALL={FIREWALL}",
                        "bash", "-c", READ_STATUS, "read-status", str(image)],
                       capture_output=True, text=True, timeout=180)
    if r.returncode:
        raise Trouble(f"Couldn't read {image.relative_to(ROOT)} in the build VM: {r.stderr.strip()[-300:]}")
    text, _, firewall = r.stdout.partition(f"\n{FIREWALL}\n")
    status, *built = text.split(f"\n{BUILT_IN} ")
    packages, programs = [], {}
    for block in status.split("\n\n"):
        f = dict(re.findall(r"^(Package|Status|Version|Source|Depends|Pre-Depends): (.+)$", block, re.M))
        if f.get("Status", "").endswith(" installed"):
            src, srcver = source_of(f["Package"], f["Version"], f.get("Source", ""))
            needs = sorted(set(re.findall(r"(?:^|[,|])\s*([a-z0-9][a-z0-9.+-]+)", f.get("Depends", "") + "," + f.get("Pre-Depends", ""))))
            packages.append({"name": f["Package"], "version": f["Version"], "source": src, "source_version": srcver, "needs": needs})
    if len(packages) < 100:
        raise Trouble(f"{image.relative_to(ROOT)} seems to have only {len(packages)} packages, which can't be right.")
    for part in built:
        name, *rows = part.splitlines()
        programs[name] = {kind + "s": [r.partition(" ")[2] for r in rows if r.startswith(kind + " ")] for kind in ("package", "function")}
        if not programs[name]["packages"] or len(programs[name]["functions"]) < 100:
            raise Trouble(f"What's built into {name} couldn't be read from {image.relative_to(ROOT)}.")
    data = {"image": stamp, "packages": packages, "programs": programs, "own_fixes": own_fixes(target, version),
            "firewall": kernel_parts(firewall)}
    write(kept, json.dumps(data))
    return data


def kernel_parts(text):
    """{kernel: "cgroupv2" | "built-in" | "no-cgroupv2" | "missing" | "unread xz"}: nft_socket
    in each kernel of the image, from READ_STATUS's last part"""
    out, kernel = {}, None
    for row in text.splitlines():
        what, _, value = row.partition(" ")
        if what == "kernel":
            kernel = value
        elif what == "nft_socket" and kernel:
            out[kernel] = value
    return out


def firewall_report(r, paint):
    """A line on what Zirah Remote's line's table (the security service's
    inet zirah_line, src/securityd/linerules.h) needs from each chip's kernel
    (the socket match's cgroupv2 part): without it the line can't be held, so
    remote desktop can't start"""
    if not r.get("firewall"):
        return []
    unread = {k: v.partition(" ")[2] for k, v in r["firewall"].items() if v.startswith("unread")}
    bad = {k: v for k, v in r["firewall"].items() if v not in ("cgroupv2", "built-in") and k not in unread}
    if unread and not bad:
        return ["", paint("1;33", "The firewall's kernel part wasn't looked at"),
                *[f"  Linux {k}'s nft_socket needs {v or 'its unpacker'} to be read, and this machine has none." for k, v in sorted(unread.items())]]
    if not bad:
        return ["", f"The firewall's kernel part is there: nft_socket with its cgroupv2 match in {some(sorted(r['firewall']))}."]
    why = {"missing": "has no nft_socket", "no-cgroupv2": "has nft_socket without its cgroupv2 match (CONFIG_SOCK_CGROUP_DATA)"}
    return ["", paint("1;31", "Zirah Remote's line can't be held in the firewall"),
            *[f"  Linux {k} {why.get(v, 'has no nft_socket')}: the security service's table for the line (inet zirah_line) needs it, "
              "and without it remote desktop can't start." for k, v in sorted(bad.items())]]


def built_in(target, version, data, lists):
    """{program: packages} with the versions they were built from. Nothing in an
    image says which those were; a build takes Debian's newest, so it's noted the
    first time a new image is looked at (right after it's built: docs/building.md)."""
    news = False
    for program in data.get("programs", {}).values():
        if isinstance(program["packages"][0], str):
            news = True
            offers = {n: [lists[s][n] for s in SUITES if s != "trixie-backports" and n in lists[s]] for n in program["packages"]}
            program["packages"] = [{"name": n, "version": v, "source": src, "source_version": srcver, "needs": []}
                                   for n, o in offers.items() if o
                                   for v, src, srcver in [max(o, key=functools.cmp_to_key(lambda a, b: compare(a[0], b[0])))]]
    if news:
        write(WORK / "packages" / f"{target}_{version}.json", json.dumps(data))
    return {name: program["packages"] for name, program in data.get("programs", {}).items()}


def addon_packages(target, version):
    """{add-on: packages}, and the add-ons with Debian packages but no list of them."""
    lists, missing = {}, []
    for info in sorted((ROOT / "out" / target / "updates" / version).glob(f"addon-*_{version}.json")):
        name = info.name[len("addon-"):-len(f"_{version}.json")]
        conf = ROOT / "mkosi/addons" / name / "addon.conf"
        noted = ROOT / "out" / target / "packages" / f"addon-{name}_{version}.txt"
        if noted.exists():
            rows = [line.split() for line in noted.read_text().splitlines() if line and not line.startswith("#")]
            lists[name] = [{"name": n, "version": v, "needs": [], **dict(zip(("source", "source_version"), source_of(n, v, f"{s} ({sv})")))}
                           for n, v, s, sv in rows]
        # (dictionaries and languages only copy words out of packages)
        elif conf.exists() and re.search(r'^\s*(?:\w+\)\s*)?PACKAGES="[^"]', conf.read_text(), re.M):
            missing.append(name)
    return lists, missing


# ---------- comparing ----------

def missing_fixes(packages, lists, dsas):
    """What Debian has newer, by source: {source: {have, newest, packages, dsas, security}}."""
    found, elsewhere = {}, []
    for p in packages:
        if (p["name"].startswith("zirah-") or "zirah" in p["version"]) and p["source"] not in REBUILT:
            continue
        # Only what came from backports is compared with backports: apt never
        # takes anything else from there
        suites = [s for s in SUITES if s != "trixie-backports" or "~bpo" in p["version"]]
        offers = [(lists[s][p["name"]], s) for s in suites if p["name"] in lists[s]]
        if not offers:
            elsewhere.append(p["name"])
            continue
        best = newest(o[0] for o, _ in offers)
        security = any(s == "trixie-security" and compare(o[0], p["version"]) > 0 for o, s in offers)
        if compare(best, p["version"]) <= 0:
            continue
        srcver = next(o[2] for o, _ in offers if o[0] == best)
        row = found.setdefault(p["source"], {"have": p["source_version"], "newest": srcver, "packages": [], "dsas": [], "security": False})
        row["packages"].append(p["name"])
        row["newest"] = newest([row["newest"], srcver])
        row["security"] |= security
    for src in {p["source"] for p in packages}:
        have = min((p["source_version"] for p in packages if p["source"] == src), key=functools.cmp_to_key(compare))
        fixes = [d for d in dsas.get(src, []) if compare(d[0], have) > 0]
        if fixes:
            row = found.setdefault(src, {"have": have, "newest": newest(d[0] for d in fixes), "packages": sorted(p["name"] for p in packages if p["source"] == src), "dsas": [], "security": True})
            row["dsas"], row["security"] = fixes, True
    return found, elsewhere


def users_of(names, packages):
    """What else in the image needs these packages."""
    return sorted({p["name"] for p in packages if p["name"] not in names and set(p["needs"]) & set(names)})


# ---------- parts Debian doesn't update ----------

def pinned(path, pattern):
    m = re.search(pattern, (ROOT / path).read_text(), re.M)
    if not m:
        raise Trouble(f"no version found in {path}")
    return m[1]


def github(repo):
    """The newest release's tag, from where its page leads (the API allows only 60 questions an hour)."""
    page = f"https://github.com/{repo}/releases/latest"
    try:
        with urllib.request.urlopen(urllib.request.Request(page, method="HEAD"), timeout=45) as r:
            place, _, tag = r.url.rpartition("/tag/")
    except OSError as e:
        raise Trouble(f"Couldn't get {page}: {e}")
    if not place:
        raise Trouble(f"no release at {page}")
    return tag.lstrip("v")


def wine():
    base = "https://dl.winehq.org/wine/source/"
    top = max(int(n) for n in re.findall(r'href="(\d+)\.[0x]/"', fetch(base).decode()))
    versions = []
    for folder in (f"{top}.x/", f"{top}.0/", f"{top - 1}.x/"):   # (a new year's first folder holds only candidates)
        try:
            versions += re.findall(r'href="wine-(\d+\.\d+(?:\.\d+)?)\.tar\.xz"', fetch(base + folder).decode())
        except Trouble:
            pass
    return newest(versions)


def tailscale():
    return newest(re.findall(r"tailscale_([\d.]+)_arm64\.tgz", fetch("https://pkgs.tailscale.com/stable/?mode=json").decode()))


def debian_sid(package):
    """The newest source version of a package in Debian's next release (sid): llama.cpp and whisper.cpp, which Zirah keeps
    a copy of from there until Debian 13 or its backports have them (docs/hand-made.md)"""
    rows = fetch(f"https://api.ftp-master.debian.org/madison?package={package}&s=sid&a=source&text=on").decode()
    return newest(r.split("|")[1].strip() for r in rows.splitlines() if r.count("|") >= 2)


BY_HAND = [   # what, where its version is set, how to find it there, the newest there is
    ("Wine (Windows apps)", "mkosi/wine/sources.sh", r"^WINE_VERSION=(\S+)", wine),
    ("rclone (cloud drives)", "scripts/build-rclone.sh", r"^VERSION=(\S+)", lambda: github("rclone/rclone")),
    ("Rosenpass (VPN keys)", "scripts/build-rosenpass.sh", r"^VERSION=(\S+)", lambda: github("rosenpass/rosenpass")),
    ("Delta Chat's core (Zirah Chat)", "scripts/build-deltachat.sh", r"^VERSION=(\S+)", lambda: github("chatmail/core")),
    ("xwayland-satellite (X11 apps)", "scripts/build-xwayland-satellite.sh", r"^VERSION=(\S+)", lambda: github("Supreeeme/xwayland-satellite")),
    ("Tailscale (add-on)", "mkosi/addons/tailscale/addon.conf", r'^PACKAGES="tailscale=([^"\s]+)"', tailscale),
    ("llama.cpp (the AI's engine)", "src/ai/CMakeLists.txt", r"/llama\.cpp_(\S+?)\.debian\.tar\.xz", lambda: debian_sid("llama.cpp")),
    ("whisper.cpp (captions)", "src/captions/CMakeLists.txt", r"/whisper\.cpp_(\S+?)\.debian\.tar\.xz", lambda: debian_sid("whisper.cpp")),
    # libpiper, copied from piper1-gpl for read aloud (src/readaloud/piper/ZIRAH.md); Debian has no Piper
    ("libpiper (read aloud's voices)", "src/readaloud/CMakeLists.txt", r'PIPER_VERSION="([^"]+)"', lambda: github("OHF-Voice/piper1-gpl")),
]


def by_hand(row):
    what, path, pattern, latest = row
    try:
        return what, path, pinned(path, pattern), latest()
    except (Trouble, ValueError, KeyError) as e:
        return what, path, None, str(e)


# ---------- the check ----------

def check(version=None):
    with cf.ThreadPoolExecutor(16) as pool:
        targets = release(version)
        images = {t: pool.submit(image_contents, t[1], t[2]) for t in targets}
        hand = [pool.submit(by_hand, row) for row in BY_HAND]
        dsa_job, holes_job, attacked_job = pool.submit(advisories), pool.submit(open_holes), pool.submit(attacked)
        now, dates = debian_now(pool)
        dsas, dsa_note = dsa_job.result()
        holes, holes_note = holes_job.result()
        used, used_note = attacked_job.result()
        seen = first_seen(holes)
        result = {"versions": {a: v for a, _, v in targets}, "security_list": dates["trixie-security"].isoformat(),
                  "checked": dt.datetime.now().astimezone().isoformat(timespec="seconds"), "packages": {}, "fixes": {},
                  "unlisted": [], "elsewhere": [], "addons": [], "notes": [n for n in (dsa_note, holes_note, used_note) if n],
                  "by_hand": [h.result() for h in hand], "holes": {}, "programs": [], "firewall": {}}
        for target in targets:
            arch, folder, v = target
            contents = images[target].result()
            image = contents["packages"]
            programs = built_in(folder, v, contents, now[ARCHES[arch]])
            if "programs" not in contents:
                result["notes"].append(f"What's built into Zirah's own programs isn't noted for {v} ({arch}), so that wasn't looked at" +
                                       (": make vm-start, then this again." if (ROOT / "out" / folder / f"zirah_{v}.raw").exists() else "."))
            result["programs"] = sorted(set(result["programs"]) | set(programs))
            if "firewall" in contents:
                result["firewall"].update({f"{k} ({arch})": v for k, v in contents["firewall"].items()} or {f"? ({arch})": "missing"})
            else:
                result["notes"].append(f"What the firewall needs from the kernel isn't noted for {v} ({arch}), so that wasn't looked at" +
                                       (": make vm-start, then this again." if (ROOT / "out" / folder / f"zirah_{v}.raw").exists() else "."))
            addons, unlisted = addon_packages(folder, v)
            result["packages"][arch] = len(image)
            result["addons"] = sorted(set(result["addons"]) | set(addons))
            result["unlisted"] = sorted(set(result["unlisted"]) | set(unlisted))
            go, go_note = go_places({c for ps in programs.values() for p in ps for c in holes.get(p["source"], {})}) if programs and holes else ({}, "")
            if go_note and go_note not in result["notes"]:
                result["notes"].append(go_note)
            for place, packages in [("", image)] + sorted(addons.items()) + sorted(programs.items()):
                functions = None
                if place in programs:
                    # (*Conn).Close in the program is Conn.Close in Go's list
                    functions = {re.sub(r"[(*)]", "", f) for f in contents["programs"][place]["functions"]}
                for src, row in unfixed(packages, holes, go, functions, contents.get("own_fixes", ())).items():
                    h = result["holes"].setdefault((src, place in programs), {
                        "source": src, "have": row["have"], "holes": {}, "minor": set(), "settled": set(), "places": [],
                        "built_in": place in programs, "urgent": URGENT.get(src, "")})
                    h["have"] = min(h["have"], row["have"], key=functools.cmp_to_key(compare))
                    for cve, hole in row["holes"].items():
                        h["holes"][cve] = {**hole, "seen": seen.get(f"{src} {cve}", 0), "attacked": cve in used}
                    h["minor"] |= row["minor"]
                    h["settled"] |= row["settled"]
                    h["places"] = sorted(set(h["places"]) | {place})
                found, elsewhere = missing_fixes(packages, now[ARCHES[arch]], dsas)
                result["elsewhere"] = sorted(set(result["elsewhere"]) | (set(elsewhere) - {"tailscale"}))
                for src, row in found.items():
                    f = result["fixes"].setdefault(f"{src} {row['have']}", {
                        "source": src, "have": row["have"], "newest": row["newest"], "security": False, "dsas": [],
                        "packages": [], "places": [], "chips": [], "users": [], "urgent": URGENT.get(src, "")})
                    f["newest"] = newest([f["newest"], row["newest"]])
                    f["security"] |= row["security"]
                    f["dsas"] = f["dsas"] or row["dsas"]
                    for key, new in (("packages", row["packages"]), ("places", [place]), ("chips", [arch]),
                                     ("users", users_of(row["packages"], image) if not place else [])):
                        f[key] = sorted(set(f[key]) | set(new))
    result["attacked_minor"] = sorted({f"{h['source']} {c}" for h in result["holes"].values() for c in h["minor"] & used})
    return result


def some(names, most=4):
    return ", ".join(names[:most]) + (f" and {len(names) - most} more" if len(names) > most else "")


def date(iso):
    d = dt.datetime.fromisoformat(iso).astimezone()
    return f"{d.day} {d:%b %H:%M}"


WEEK = 7 * 86400


def many(n, one="problem"):
    return f"{n} {one}{'s' * (n != 1)}"


def holes_report(r, paint):
    """Known holes Debian hasn't fixed: a line for each package that matters, not
    for each hole. (There are always hundreds in the kernel alone.)"""
    rows = sorted(r["holes"].values(), key=lambda h: (-len(h["holes"]), h["source"]))
    open_ = [h for h in rows if h["holes"]]
    if not rows:
        return []
    out = ["", paint("1;33", f"Known, but not fixed in Debian 13 yet: {many(sum(len(h['holes']) for h in open_))} in {many(len(open_), 'package')}")]
    used = [f"{h['source']} {c}" for h in open_ for c, x in sorted(h["holes"].items()) if x["attacked"]]
    if used:
        out.append("  " + paint("1;31", f"Attackers use these already: {', '.join(used)}"))
    for title, group in (("What faces strangers or guards the system", [h for h in open_ if h["urgent"] and not h["built_in"]]),
                         ("Built into Zirah's own programs (only what's really in them)", [h for h in open_ if h["built_in"]])):
        if group:
            out.append(f"  {title}:")
        for h in group:
            fixed = [x["fixed"] for x in h["holes"].values() if x["fixed"] not in ("", "0")]
            n = len(h["holes"])
            state = "no fix in Debian yet" if not fixed else f"fixed in {newest(fixed)}" if len(fixed) == n else f"{len(fixed)} fixed in {newest(fixed)}"
            new = sum(x["seen"] > time.time() - WEEK for x in h["holes"].values())
            out.append(f"    {h['source']}  {h['have']}: {many(n)}, {state}" + (f", {new} new this week" if new else "") +
                       (f"  ({h['urgent']})" if h["urgent"] and not h["built_in"] else f"  (in {some(h['places'])})" if h["built_in"] else ""))
    others = [f"{h['source']} {len(h['holes'])}" for h in open_ if not h["urgent"] and not h["built_in"]]
    if others:
        out.append(f"  Others: {some(others, 12)}")
    new = sorted(((x["seen"], h["source"], c, x["about"]) for h in open_ if h["source"] != "linux" for c, x in h["holes"].items()
                  if x["seen"] > time.time() - WEEK), reverse=True)
    if new:
        out.append("  New this week" + (" (without the kernel's)" if any(h["source"] == "linux" for h in open_) else "") + ":")
        out += [f"    {src} {cve}: {about[:110].rstrip()}{'…' * (len(about) > 110)}" for _, src, cve, about in new[:10]]
        if len(new) > 10:
            out.append(f"    and {len(new) - 10} more")
    minor, settled = sum(len(h["minor"]) for h in rows), sum(len(h["settled"]) for h in rows)
    left = [f"{minor} that Debian calls minor"] * bool(minor) + [f"{settled} that Zirah fixed itself or that can wait (LOOKED_AT)"] * bool(settled)
    if left:
        out.append(f"  Not counted: {' and '.join(left)}.")
    if r["attacked_minor"]:
        out.append(f"  Minor for Debian, though attackers use it elsewhere: {some(r['attacked_minor'])}")
    out += ["  These come by themselves once Debian has the fix. One that can't wait: take the fix in by hand, as src/friend/fixes does.",
            f"  Each package's holes: {TRACKER}/source-package/NAME"]
    return out


def report(r, colour=False):
    def paint(code, s):
        return f"\033[{code}m{s}\033[0m" if colour else s
    versions = sorted(set(r["versions"].values()), key=functools.cmp_to_key(compare))   # 0.9.9 before 0.9.10
    out = [f"Zirah {' and '.join(versions)} ({' and '.join(r['versions'])}) against Debian 13, checked {date(r['checked'])}",
           f"Debian's security list is from {date(r['security_list'])}."]
    fixes = list(r["fixes"].values())
    groups = [("Security fixes to release soon", "1;31", [f for f in fixes if f["security"] and f["urgent"]]),
              ("Security fixes for the next version", "1;33", [f for f in fixes if f["security"] and not f["urgent"]]),
              ("Other updates", "1", [f for f in fixes if not f["security"]])]
    for title, code, rows in groups:
        if not rows:
            continue
        out += ["", paint(code, f"{title}: {len(rows)}")]
        for f in sorted(rows, key=lambda f: f["source"]):
            out.append(f"  {f['source']}  {f['have']} -> {f['newest']}" + (f"  ({f['urgent']})" if f["urgent"] else ""))
            for fixed, dsa, day, cves in f["dsas"][:3]:   # (newest first)
                out.append(f"      {dsa}, {day}" + (f", {cves} problem{'s' * (cves != 1)} fixed" if cves else "") + f": https://security-tracker.debian.org/tracker/{dsa}")
            if len(f["dsas"]) > 3:
                out.append(f"      and {len(f['dsas']) - 3} earlier, back to {f['dsas'][-1][2]}; {sum(d[3] for d in f['dsas'])} problems in all")
            where = ["the system" if not p else f"{p} (built in)" if p in r["programs"] else f"the {p} add-on" for p in f["places"]]
            chips = "" if len(f["chips"]) == len(r["versions"]) else f", {f['chips'][0]} only"
            out.append(f"      in {some(where)}{chips}: {some(f['packages'])}" + (f"; needed by {some(f['users'])}" if f["users"] else ""))
            if f["source"] in REBUILT:
                out.append(f"      Zirah's own build of it: make {REBUILT[f['source']]} for each chip first")
    if not fixes:
        out += ["", paint("1;32", "Nothing is missing: every Debian package is the newest.")]
    else:
        out += ["", "The next image build takes these by itself; people get them when that version is published."]
    out += holes_report(r, paint)
    out += firewall_report(r, paint)
    newer = [h for h in r["by_hand"] if h[2] and compare(h[3], h[2]) > 0]
    failed = [h for h in r["by_hand"] if not h[2]]
    out += ["", paint("1", "Set by hand (Debian doesn't update these)")]
    out += [f"  {what}  {have} -> {latest}   set in {path}" for what, path, have, latest in newer]
    current = [h[0].split(" (")[0] for h in r["by_hand"] if h[2] and h not in newer]
    if current:
        out.append(f"  Newest already: {', '.join(current)}")
    out += [f"  {what}: couldn't check ({why})" for what, _, _, why in failed]
    notes = list(r["notes"])
    if r["unlisted"]:
        notes.append(f"Not checked, as these add-ons were built before their packages were noted down: {', '.join(r['unlisted'])}.")
    if r["elsewhere"]:
        notes.append(f"Not in Debian 13's lists: {some(r['elsewhere'], 8)}.")
    count = " / ".join(str(n) for n in r["packages"].values())
    out += [""] + notes + [f"Looked at {count} packages in the system" + (f", the add-ons {', '.join(r['addons'])}" if r["addons"] else "") +
                           (f", and what's built into {', '.join(r['programs'])}." if r["programs"] else ".")]
    return "\n".join(out)


# ---------- every morning ----------

def notify(title, text):
    """A Mac notification. (The words go in as arguments, never into the script.)"""
    print(f"notification: {title}: {text}")
    if os.environ.get("ZIRAH_DEBIAN_CHECK_QUIET"):
        return
    subprocess.run(["/usr/bin/osascript", "-e", "on run argv", "-e", "display notification (item 2 of argv) with title (item 1 of argv)",
                    "-e", "end run", title, text], check=False, timeout=30)


def daily(now=None):
    """Says something only when it matters:
    - a fix to release soon: the day it's found, then weekly while it's missing;
    - a hole that Debian hasn't fixed but attackers use: the same;
    - other security fixes: together, once a week at most;
    - new holes without a fix in what faces strangers, guards the system or is
      built into our programs (the kernel has new ones every day, so not those):
      together, once a week at most;
    - no check has worked for three days: once, then weekly.
    Ordinary updates, older holes and newer hand-set versions are only in the report."""
    now = now or time.time()
    kept = WORK / "daily.json"
    try:
        state = json.loads(kept.read_text())
    except (OSError, ValueError):
        state = {}
    told = state.setdefault("told", {})
    state.setdefault("worked", now)

    def due(key):
        return now - told.get(key, 0) >= WEEK - 3600   # (an hour's slack: "every morning" isn't exact)

    try:
        r = check()
    except Exception as e:   # whatever it was, silence would look like "all fine"
        print(f"{time.strftime('%F %T')} {type(e).__name__}: {e}")
        if now - state["worked"] >= 3 * 86400 - 3600 and due("trouble"):
            notify("Zirah: Debian not checked", f"No check has worked since {time.strftime('%-d %b', time.localtime(state['worked']))}. Run make debian-check to see why.")
            told["trouble"] = now
        write(kept, json.dumps(state, indent=1))
        return 1
    state["worked"] = now
    told.pop("trouble", None)
    write(WORK / "report.txt", report(r) + "\n")
    security = [f for f in r["fixes"].values() if f["security"]]
    soon = {f"{f['source']} {f['newest']}": f["source"] for f in security if f["urgent"]}
    later = {f"{f['source']} {f['newest']}": f["source"] for f in security if not f["urgent"]}
    struck, unfixed_ = {}, []
    for h in r["holes"].values():
        for cve, x in h["holes"].items():
            if x["attacked"]:
                struck[f"attacked {h['source']} {cve}"] = h["source"]
            if (h["urgent"] or h["built_in"]) and h["source"] != "linux" and x["seen"] > told.get("holes", 0):
                unfixed_.append((x["seen"], h["source"]))
    print(f"{time.strftime('%F %T')} checked: {len(soon)} to release soon, {len(later)} for the next version, "
          f"{len(unfixed_)} new without a fix, {len(struck)} without a fix that attackers use" if unfixed_ or struck else
          f"{time.strftime('%F %T')} checked: {len(soon)} to release soon, {len(later)} for the next version")
    version = newest(r["versions"].values())
    fresh, hit = [k for k in soon if due(k)], [k for k in struck if due(k)]
    if fresh:
        names = some(sorted({soon[k] for k in fresh}), 3)
        notify("Zirah needs a new version soon", f"Debian fixed security problems in {names}. Zirah {version} doesn't have this yet. Details: make debian-check")
    if hit:
        names = some(sorted({struck[k] for k in hit}), 3)
        notify("Attackers use a hole Debian hasn't fixed", f"It's in {names}, which Zirah {version} has. Details: make debian-check")
    told.update({k: now for k in fresh + hit})
    if not fresh and not hit:
        if later and due("later"):
            names = some(sorted(set(later.values())), 3)
            notify("Security fixes for the next Zirah", f"{names}: fixed in Debian, not yet in Zirah {version}. Details: make debian-check")
            told["later"] = now
        elif unfixed_ and due("holes"):
            names = some(sorted({src for _, src in unfixed_}), 3)
            notify("New holes without a fix in Debian", f"{names}: known this week, not fixed in Debian yet, also in Zirah {version}. Details: make debian-check")
            told["holes"] = max(seen for seen, _ in unfixed_)
    # What's fixed by now is forgotten
    state["told"] = {k: t for k, t in told.items() if k in soon or k in struck or k in ("later", "holes", "trouble")}
    write(kept, json.dumps(state, indent=1))
    return 0


LABEL = "org.zirah.debian-check"
AGENT = Path.home() / "Library/LaunchAgents" / f"{LABEL}.plist"


def launchctl(*args):
    return subprocess.run(["/bin/launchctl", *args], capture_output=True, text=True)


def daily_on():
    WORK.mkdir(parents=True, exist_ok=True)
    tools = [str(Path(p).parent) for p in (shutil.which("limactl"), shutil.which("python3")) if p]
    write(AGENT, plistlib.dumps({
        "Label": LABEL,
        "ProgramArguments": [shutil.which("python3") or sys.executable, str(Path(__file__).resolve()), "--daily"],
        "EnvironmentVariables": {"PATH": ":".join(dict.fromkeys(tools + ["/usr/bin", "/bin", "/usr/sbin", "/sbin"]))},
        # A Mac asleep at 10 does it when it wakes
        "StartCalendarInterval": {"Hour": 10, "Minute": 0},
        "StandardOutPath": str(WORK / "daily.log"), "StandardErrorPath": str(WORK / "daily.log"),
        "ProcessType": "Background", "LowPriorityIO": True, "Nice": 10}))
    launchctl("bootout", f"gui/{os.getuid()}/{LABEL}")
    r = launchctl("bootstrap", f"gui/{os.getuid()}", str(AGENT))
    if r.returncode:
        raise Trouble(f"macOS didn't take the daily check: {r.stderr.strip()}")
    print("On: Debian is checked every day at 10:00 (or when the Mac next wakes). You hear about it only when it matters.\n"
          "Off again: make debian-check-off")


def daily_off():
    launchctl("bootout", f"gui/{os.getuid()}/{LABEL}")
    AGENT.unlink(missing_ok=True)
    print("Off: Debian isn't checked by itself any more. make debian-check still works.")


def main(args):
    if args == ["--daily"]:
        return daily()
    if args == ["--daily-on"]:
        return daily_on()
    if args == ["--off"]:
        return daily_off()
    if len(args) > 1 or (args and not re.fullmatch(r"\d+(\.\d+)*", args[0])):
        print(__doc__.split("Where things")[0].strip(), file=sys.stderr)
        return 2
    r = check(*args)
    if not args:
        write(WORK / "report.txt", report(r) + "\n")
    print(report(r, sys.stdout.isatty() and not os.environ.get("NO_COLOR")))
    return 0


if __name__ == "__main__":
    try:
        sys.exit(main(sys.argv[1:]))
    except Trouble as e:
        sys.exit(f"debian-check: {e}")
    except KeyboardInterrupt:
        sys.exit(130)
