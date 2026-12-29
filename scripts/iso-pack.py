#!/usr/bin/env python3
"""Zirah's .iso: one file that is a USB stick, a DVD and a virtual machine's
disc at once (docs/design.md, ".iso downloads"). Runs in the build VM
(xorriso, mtools, dosfstools); scripts/publish.sh image runs it.

    iso-pack.py pack RAW ISO VERSION ARCH BUILT
        ISO from RAW, a sealed stick image (ESP, then /usr's signature,
        verity and /usr itself, /usr last at its own size):
        - an ISO 9660 + Joliet file system with README.txt, its Primary
          Volume Descriptor naming it ZIRAH_<VERSION>_<ARCH> and saying
          "VENTOY COMPATIBLE" (Ventoy then adds nothing of its own);
        - after it, as GPT partitions, a small FAT ESP with the stick ESP's
          files (shim, systemd-boot, the UKI, Zirah's key), and the stick's
          /usr partitions byte for byte, with the stick's types, partition
          UUIDs (/usr's are the halves of its root hash), labels and flags;
        - El Torito: the UEFI start entry is that ESP; a BIOS entry and the
          MBR's boot code only print "Zirah needs UEFI". The ESP is more than
          El Torito's 32 MiB can name, so its entry names 0 sectors, and the
          volume descriptors' size is set to the whole file: UEFI firmware
          (EDK II's ElTorito.c) then reads from the entry to the volume's end,
          where xorriso's own size, the ISO 9660 part alone, gave it nothing.
        BUILT (unix seconds) dates everything in it: the same RAW gives the
        same ISO.
    iso-pack.py check ISO [RAW]
        The ISO as a stick (GPT, both copies and their checksums, /usr last,
        nothing past the file), as a disc (El Torito's UEFI entry is the ESP,
        the Ventoy mark, the volume name) and against RAW: the same /usr
        partitions, bytes and UUIDs, the ESP's UUID and files. Exit 1 if
        anything doesn't hold.
"""
import binascii, hashlib, os, re, shutil, struct, subprocess, sys, tempfile, time, uuid

SECTOR = 512
CD = 2048
MiB = 1 << 20
ESP_TYPE = uuid.UUID("c12a7328-f81f-11d2-ba4b-00a0c93ec93b")
# /usr, its verity and verity signature (Discoverable Partitions Specification)
USR = {"x86-64": ("8484680c-9521-48c6-9c11-b0720656f69e", "77ff5f63-e7b6-4633-acf4-1565b864c0e6", "e7bb33fb-06cf-4e81-8273-e543b413e2e2"),
       "arm64": ("b0e01050-ee5f-4390-949a-9101b17104e9", "6e11a4e7-fbca-4ded-b9e9-e1a512bb664e", "c23ce4ff-44bd-4b00-b2d4-b41b3419e02a")}
VENTOY = "VENTOY COMPATIBLE"
CHUNK = 8 << 20
GITHUB_LIMIT = 2 << 30     # a release file must be smaller

# The BIOS's start (an MBR's first 440 bytes, and El Torito's BIOS entry):
# print MESSAGE, then wait. 16-bit real mode, at 0000:7C00 either way:
#   cli; jmp 0000:7C06; xor ax,ax; mov ds,ax; mov ss,ax; mov sp,7C00h; sti; cld
#   mov si,msg; next: lodsb; test al,al; jz stop; mov ah,0Eh; mov bx,7; int 10h
#   jmp next; stop: hlt; jmp stop; msg: …, 0
MESSAGE = ("\r\nThis computer started Zirah the old way (BIOS, CSM or Legacy).\r\n"
           "Zirah needs UEFI. In this computer's firmware settings, turn on UEFI\r\n"
           "(and turn off CSM or Legacy start), then start from Zirah again.\r\n")


def bios_code():
    msg_at = 37
    code = bytes([0xFA, 0xEA, 0x06, 0x7C, 0x00, 0x00, 0x31, 0xC0, 0x8E, 0xD8, 0x8E, 0xD0, 0xBC, 0x00, 0x7C,
                  0xFB, 0xFC, 0xBE]) + struct.pack("<H", 0x7C00 + msg_at) + bytes(
                 [0xAC, 0x84, 0xC0, 0x74, 0x09, 0xB4, 0x0E, 0xBB, 0x07, 0x00, 0xCD, 0x10, 0xEB, 0xF2, 0xF4, 0xEB, 0xFD])
    assert len(code) == msg_at
    out = code + MESSAGE.encode("ascii") + b"\0"
    assert len(out) <= 440, len(out)
    return out


def sha256_range(path, start, size):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        f.seek(start)
        left = size
        while left:
            b = f.read(min(CHUNK, left))
            if not b:
                raise ValueError(f"{path} ends before byte {start + size}")
            h.update(b)
            left -= len(b)
    return h.hexdigest()


def copy_range(src, start, size, dst):
    with open(src, "rb") as f, open(dst, "wb") as o:
        f.seek(start)
        left = size
        while left:
            b = f.read(min(CHUNK, left))
            if not b:
                raise ValueError(f"{src} ends before byte {start + size}")
            o.write(b)
            left -= len(b)


# ---- GPT ----------------------------------------------------------------------

class Gpt:
    """A disk's GPT, as the file has it (512-byte sectors)."""
    def __init__(self, path):
        self.path = path
        self.size = os.path.getsize(path)
        with open(path, "rb") as f:
            self.mbr = f.read(SECTOR)
            self.header = f.read(SECTOR)
            (sig, rev, hsize, hcrc, _, self.my_lba, self.alt_lba, self.first, self.last, dguid, self.entries_lba,
             self.count, self.esize, self.ecrc) = struct.unpack_from("<8sIIIIQQQQ16sQIII", self.header)
            if sig != b"EFI PART":
                raise ValueError(f"{path}: no GPT")
            self.hsize = hsize
            self.disk_guid = uuid.UUID(bytes_le=dguid)
            f.seek(self.entries_lba * SECTOR)
            self.table = f.read(self.count * self.esize)
        self.parts = []
        for i in range(self.count):
            e = self.table[i * self.esize:(i + 1) * self.esize]
            t, u, s, l, a = struct.unpack_from("<16s16sQQQ", e)
            if t == bytes(16):
                continue
            self.parts.append({"n": i + 1, "type": uuid.UUID(bytes_le=t), "uuid": uuid.UUID(bytes_le=u), "first": s, "last": l,
                               "start": s * SECTOR, "size": (l - s + 1) * SECTOR, "attrs": a,
                               "name": e[56:128].decode("utf-16-le").split("\0")[0]})
        self.parts.sort(key=lambda p: p["first"])

    def header_ok(self, header, entries):
        h = bytearray(header[:self.hsize])
        crc = struct.unpack_from("<I", h, 16)[0]
        struct.pack_into("<I", h, 16, 0)
        return binascii.crc32(bytes(h)) == crc and binascii.crc32(entries) == struct.unpack_from("<I", header, 88)[0]

    def backup(self):
        with open(self.path, "rb") as f:
            f.seek(self.alt_lba * SECTOR)
            header = f.read(SECTOR)
            if header[:8] != b"EFI PART":
                return None, None
            elba = struct.unpack_from("<Q", header, 72)[0]
            f.seek(elba * SECTOR)
            return header, f.read(self.count * self.esize)


def rewrite_gpt(path, parts, disk_guid):
    """The GPT xorriso wrote, as the stick's: its partitions (the appended
    ones, found by where they start) become entries 1 to 4 with the stick's
    type, UUID, name and flags; xorriso's own entries (the ISO 9660 file
    system's, any gap) go, and the first usable sector is the ESP's, so
    nothing is ever made over the disc's file system. Both copies, new CRCs."""
    with open(path, "r+b") as f:
        f.seek(SECTOR)
        primary = bytearray(f.read(SECTOR))
        assert primary[:8] == b"EFI PART"
        hsize, = struct.unpack_from("<I", primary, 12)
        alt, = struct.unpack_from("<Q", primary, 32)
        elba, count, esize = struct.unpack_from("<QII", primary, 72)
        f.seek(elba * SECTOR)
        old = f.read(count * esize)
        spans = []
        for i in range(count):
            e = old[i * esize:(i + 1) * esize]
            if e[:16] == bytes(16):
                continue
            first, last = struct.unpack_from("<QQ", e, 32)
            spans.append((first, last))
        spans.sort()
        # The appended partitions, in order and by their sizes (before them
        # xorriso's entry for the ISO 9660 file system)
        table = bytearray(count * esize)
        found = []
        for t, u, name, attrs, size in parts:
            sp = next((sp for sp in spans if sp not in found and (sp[1] - sp[0] + 1) * SECTOR == size
                       and (not found or sp[0] > found[-1][1])), None)
            if sp is None:
                raise ValueError(f"xorriso wrote no partition of {size} bytes for {name}")
            found.append(sp)
        for n, ((t, u, name, attrs, size), (first, last)) in enumerate(zip(parts, found)):
            o = n * esize
            table[o:o + 16] = t.bytes_le
            table[o + 16:o + 32] = u.bytes_le
            struct.pack_into("<QQQ", table, o + 32, first, last, attrs)
            table[o + 56:o + 128] = name.encode("utf-16-le").ljust(72, b"\0")[:72]
        ecrc = binascii.crc32(bytes(table))
        f.seek(alt * SECTOR)
        backup = bytearray(f.read(SECTOR))
        assert backup[:8] == b"EFI PART", "no backup GPT header"
        belba, = struct.unpack_from("<Q", backup, 72)
        for h in (primary, backup):
            struct.pack_into("<Q", h, 40, found[0][0])
            h[56:72] = disk_guid.bytes_le
            struct.pack_into("<I", h, 88, ecrc)
            struct.pack_into("<I", h, 16, 0)
            struct.pack_into("<I", h, 16, binascii.crc32(bytes(h[:hsize])))
        f.seek(SECTOR); f.write(primary)
        f.seek(elba * SECTOR); f.write(table)
        f.seek(alt * SECTOR); f.write(backup)
        f.seek(belba * SECTOR); f.write(table)


def stick_parts(raw, arch):
    g = Gpt(raw)
    usr_t, ver_t, sig_t = (uuid.UUID(x) for x in USR[arch])
    by = {p["type"]: p for p in g.parts}
    want = {"esp": ESP_TYPE, "sig": sig_t, "verity": ver_t, "usr": usr_t}
    got = {}
    for k, t in want.items():
        same = [p for p in g.parts if p["type"] == t]
        if len(same) != 1:
            raise ValueError(f"{raw}: {len(same)} partitions of the type of {k} ({t}); a stick image has one")
        got[k] = same[0]
    order = [p["type"] for p in g.parts]
    if order != [ESP_TYPE, sig_t, ver_t, usr_t]:
        raise ValueError(f"{raw}: its partitions are {[str(t) for t in order]}, not ESP, signature, verity, /usr (mkosi.repart 00, 04, 05, 10)")
    if not got["usr"]["name"].startswith("zirah_"):
        raise ValueError(f"{raw}: /usr is called {got['usr']['name']}")
    return g, got


# ---- the ESP ----------------------------------------------------------------

def mtools_env():
    e = dict(os.environ, MTOOLS_SKIP_CHECK="1", MTOOLS_NO_VFAT="0", LC_ALL="C.UTF-8", TZ="UTC")
    return e


def esp_files(img):
    """Every file on a FAT image: (path, size), by mtools (nothing mounted)."""
    out = subprocess.run(["mdir", "-/", "-b", "-a", "-i", img, "::/"], env=mtools_env(), check=True,
                         capture_output=True, text=True).stdout.split("\n")
    files = []
    for line in out:
        line = line.strip()
        if not line or line.endswith("/"):
            continue
        path = line[2:] if line.startswith("::") else line
        files.append(path)
    return files


def make_esp(raw, part, work, built):
    """A FAT32 image with the stick ESP's files, as small as they allow (plus
    room for Secure Boot's MOK list and a little more), every date BUILT."""
    big = os.path.join(work, "stick-esp.img")
    copy_range(raw, part["start"], part["size"], big)
    tree = os.path.join(work, "esp")
    os.mkdir(tree)
    subprocess.run(["mcopy", "-s", "-p", "-n", "-i", big, "::/*", tree + "/"], env=mtools_env(), check=True)
    total, n = 0, 0
    for d, _, fs in os.walk(tree):
        for f in fs:
            p = os.path.join(d, f)
            total += (os.path.getsize(p) + 4095) // 4096 * 4096
            n += 1
            os.utime(p, (built, built))
        os.utime(d, (built, built))
    if n == 0:
        raise ValueError("the stick's ESP has no files")
    size = max(40, (total * 105 // 100 + 8 * MiB) // MiB + 1)
    img = os.path.join(work, "esp.img")
    with open(img, "wb") as f:
        f.truncate(size * MiB)
    volid = hashlib.sha256(f"zirah-iso-esp-{built}".encode()).hexdigest()[:8]
    subprocess.run(["/usr/sbin/mkfs.vfat", "-F", "32", "-S", "512", "-s", "1", "-n", "ZIRAH", "-i", volid, img], check=True, stdout=subprocess.DEVNULL)
    env = mtools_env()
    env["SOURCE_DATE_EPOCH"] = str(built)
    for name in sorted(os.listdir(tree)):
        subprocess.run(["mcopy", "-s", "-p", "-m", "-i", img, os.path.join(tree, name), "::/"], env=env, check=True)
    print(f"  ESP: {n} files, {total / 1e6:.1f} MB, in {size} MiB")
    return img


# ---- pack -------------------------------------------------------------------

def readme(version, arch):
    pc = "PCs (x86-64)" if arch == "x86-64" else "ARM computers (arm64)"
    lines = [
        f"Zirah {version} for {pc}",
        "",
        "This file is Zirah as a USB stick, a DVD and a virtual machine's disc at once.",
        "",
        "- A USB stick: write the whole file to it with Zirah USB Maker",
        "  (https://zirah.org/download.html). Etcher, and Rufus in DD Image mode, can too.",
        "- A virtual machine: attach the file as its CD/DVD, with UEFI on.",
        "  Zirah starts from it, and Install Zirah puts it on the machine's disk.",
        "- A DVD: burn the file as a disc image onto a single-layer DVD.",
        "",
        "Zirah needs UEFI, and from a DVD 4 GB of memory: it keeps everything in memory",
        "there, and nothing after turning off.",
        "",
        "Check it before you use it: SHA256SUMS beside it on the download page names",
        "this file, and SHA256SUMS is signed with Zirah's keys (the page says how).",
        "",
    ]
    return "\r\n".join(lines).encode("utf-8")


def pack(raw, iso, version, arch, built):
    if arch not in USR:
        sys.exit("ARCH: x86-64 or arm64")
    if not re.fullmatch(r"[0-9]+(\.[0-9]+){1,2}", version):
        sys.exit("VERSION: like 0.9.12")
    built = int(built)
    g, p = stick_parts(raw, arch)
    if p["usr"]["name"] != f"zirah_{version}":
        sys.exit(f"{raw}: /usr is {p['usr']['name']}, not zirah_{version}")
    for x in (os.path.dirname(os.path.abspath(iso)),):
        if not os.path.isdir(x):
            sys.exit(f"{x}: no such folder")
    print(f"Making {os.path.basename(iso)} from {os.path.basename(raw)}:", flush=True)
    work = tempfile.mkdtemp(prefix="iso-pack.", dir="/var/tmp")
    try:
        esp = make_esp(raw, p["esp"], work, built)
        imgs = {}
        for k in ("sig", "verity", "usr"):
            imgs[k] = os.path.join(work, k + ".img")
            copy_range(raw, p[k]["start"], p[k]["size"], imgs[k])
        tree = os.path.join(work, "tree")
        os.makedirs(os.path.join(tree, "boot"))
        with open(os.path.join(tree, "README.txt"), "wb") as f:
            f.write(readme(version, arch))
        code = bios_code()
        with open(os.path.join(tree, "boot", "bios.img"), "wb") as f:
            f.write(code.ljust(CD, b"\0"))
        sysarea = os.path.join(work, "sysarea.img")
        with open(sysarea, "wb") as f:
            f.write(code.ljust(32768, b"\0"))
        for d, ds, fs in os.walk(tree):
            for x in ds + fs:
                os.utime(os.path.join(d, x), (built, built))
        stamp = time.strftime("%Y%m%d%H%M%S00", time.gmtime(built))
        volume = f"ZIRAH_{version}_{arch}".upper().replace(".", "_").replace("-", "_")[:32]
        tmp = iso + ".new"
        cmd = ["xorriso", "-as", "mkisofs", "-o", tmp,
               "-V", volume, "-A", VENTOY, "-publisher", "ZIRAH", "-p", "ZIRAH ISO-PACK",
               "-iso-level", "3", "-J", "-joliet-long", "-r",
               f"--modification-date={stamp}", "--set_all_file_dates", stamp,
               "-G", sysarea,
               "-b", "boot/bios.img", "-no-emul-boot", "-boot-load-size", "4", "-c", "boot/boot.cat", "--boot-catalog-hide",
               "-hide", "boot", "-hide-joliet", "boot",
               "-eltorito-alt-boot", "-e", "--interval:appended_partition_1:all::", "-no-emul-boot",
               "-append_partition", "1", str(ESP_TYPE), esp,
               "-append_partition", "2", str(p["sig"]["type"]), imgs["sig"],
               "-append_partition", "3", str(p["verity"]["type"]), imgs["verity"],
               "-append_partition", "4", str(p["usr"]["type"]), imgs["usr"],
               "-appended_part_as_gpt", "-partition_cyl_align", "off", "-no-pad",
               tree]
        r = subprocess.run(cmd, capture_output=True, text=True)
        if r.returncode != 0:
            sys.stderr.write(r.stderr)
            sys.exit("xorriso couldn't make the .iso")
        # The stick's names for the partitions: types, UUIDs, labels, flags
        rewrite_gpt(tmp, [(p[k]["type"], p[k]["uuid"], p[k]["name"], p[k]["attrs"],
                           os.path.getsize(esp) if k == "esp" else p[k]["size"]) for k in ("esp", "sig", "verity", "usr")],
                    g.disk_guid)
        whole_volume(tmp)
        os.chmod(tmp, 0o644)
        os.utime(tmp, (built, built))
        os.replace(tmp, iso)
    finally:
        shutil.rmtree(work, ignore_errors=True)
        if os.path.exists(iso + ".new"):
            os.remove(iso + ".new")
    size = os.path.getsize(iso)
    print(f"  {os.path.basename(iso)}: {size:,} bytes ({size / 1e9:.2f} GB){'' if size < GITHUB_LIMIT else ', too big for a GitHub release file'}")
    return 0 if check(iso, raw) == 0 else 1


def volume_descriptors(f):
    """(sector, the descriptor) for each ISO 9660 volume descriptor, sector 16 on."""
    out = []
    for n in range(16, 64):
        f.seek(n * CD)
        d = f.read(CD)
        if d[1:6] != b"CD001":
            break
        out.append((n, d))
        if d[0] == 255:
            break
    return out


def whole_volume(path):
    """The Primary and Supplementary (Joliet) Volume Descriptors' volume
    space size (both-endian, bytes 80-87) set to the whole file in 2048-byte
    blocks: with El Torito's UEFI entry naming 0 sectors, EDK II's firmware
    gives that image the volume's end minus its start, and xorriso's size
    stops before the appended partitions."""
    size = os.path.getsize(path)
    if size % CD:
        sys.exit(f"{path} isn't a whole number of 2048-byte blocks")
    blocks = size // CD
    with open(path, "r+b") as f:
        for n, d in volume_descriptors(f):
            if d[0] in (1, 2):
                f.seek(n * CD + 80)
                f.write(struct.pack("<I", blocks) + struct.pack(">I", blocks))


# ---- check -------------------------------------------------------------------

def check(iso, raw=None):
    bad = []
    try:
        g = Gpt(iso)
    except (OSError, ValueError) as e:
        print(f"  REFUSED: {e}", file=sys.stderr)
        return 1
    size = g.size
    arch = next((a for a, ts in USR.items() if any(str(p["type"]) == ts[0] for p in g.parts)), None)
    if arch is None:
        bad.append("no /usr partition of either architecture")
        arch = "x86-64"
    usr_t, ver_t, sig_t = (uuid.UUID(x) for x in USR[arch])
    print(f"  {os.path.basename(iso)}: {size:,} bytes, {arch}, GPT {g.disk_guid}")
    if size % CD:
        bad.append(f"{size} bytes isn't whole 2048-byte disc sectors")
    if g.mbr[510:512] != b"\x55\xaa":
        bad.append("no MBR signature")
    if g.mbr[:len(bios_code())] != bios_code():
        bad.append("the MBR's boot code isn't the UEFI message")
    if not any(g.mbr[446 + 16 * i + 4] == 0xEE for i in range(4)):
        bad.append("no protective MBR partition")
    # Both GPT copies, whole and matching
    with open(iso, "rb") as f:
        f.seek(g.entries_lba * SECTOR)
        entries = f.read(g.count * g.esize)
    if not g.header_ok(g.header, entries):
        bad.append("the primary GPT's checksums don't hold")
    bh, be = g.backup()
    if bh is None:
        bad.append("no backup GPT header")
    else:
        if not g.header_ok(bh, be):
            bad.append("the backup GPT's checksums don't hold")
        if be != entries:
            bad.append("the backup GPT's entries aren't the primary's")
    if g.alt_lba != size // SECTOR - 1:
        bad.append(f"the backup GPT header isn't the file's last sector ({g.alt_lba} of {size // SECTOR})")
    for q in g.parts:
        if q["last"] > g.last:
            bad.append(f"partition {q['n']} ends past the GPT's last usable sector")
    types = [q["type"] for q in g.parts]
    if types != [ESP_TYPE, sig_t, ver_t, usr_t]:
        bad.append(f"the partitions are {[str(t) for t in types]}: ESP, signature, verity, /usr, in that order, expected")
    else:
        esp, sig, ver, usr = g.parts
        if [q["n"] for q in g.parts] != [1, 2, 3, 4]:
            bad.append("the partitions aren't numbered 1 to 4 in disk order")
        for q in g.parts:
            print(f"    {q['n']} {q['name'] or '(no name)':24} {q['size'] / 1e6:10.1f} MB  at {q['start']:,}  {q['uuid']}")
        if not usr["name"].startswith("zirah_") or ver["name"] != usr["name"] + "_verity" or sig["name"] != usr["name"] + "_verity_sig":
            bad.append(f"the /usr partitions are called {usr['name']}, {ver['name']}, {sig['name']}")
        if usr["start"] % 4096:
            print("    (note: /usr doesn't start at a 4 KiB boundary)")
        # El Torito: the Boot Record Volume Descriptor (sector 17), its catalogue,
        # and the UEFI entry: the ESP
        with open(iso, "rb") as f:
            f.seek(16 * CD)
            pvd = f.read(CD)
            f.seek(17 * CD)
            brvd = f.read(CD)
            vol = pvd[40:72].decode("ascii", "replace").rstrip()
            appl = pvd[574:702].decode("ascii", "replace").rstrip()
            if pvd[0:6] != b"\x01CD001":
                bad.append("no ISO 9660 Primary Volume Descriptor")
            if VENTOY not in pvd[318:703].decode("ascii", "replace"):
                bad.append(f"Ventoy's mark ({VENTOY}) isn't in the volume descriptor")
            # Each volume descriptor's size is the whole file (whole_volume)
            for n, d in volume_descriptors(f):
                if d[0] in (1, 2):
                    le, = struct.unpack_from("<I", d, 80)
                    be, = struct.unpack_from(">I", d, 84)
                    if le != be or le * CD != os.path.getsize(iso):
                        bad.append(f"the volume descriptor in sector {n} says {le * CD:,} bytes, not the whole file: UEFI couldn't read the ESP from a disc")
            print(f"    disc: {vol}, made by {appl}")
            if brvd[0:7] != b"\x00CD001\x01" or not brvd[7:39].startswith(b"EL TORITO SPECIFICATION"):
                bad.append("no El Torito boot record")
            else:
                f.seek(struct.unpack_from("<I", brvd, 71)[0] * CD)
                cat = f.read(CD)
                efi = None
                bios = cat[32:64]
                if cat[0] != 1 or cat[30:32] != b"\x55\xaa":
                    bad.append("El Torito's catalogue isn't valid")
                if bios[0] != 0x88:
                    bad.append("El Torito's first entry (BIOS) can't start")
                o = 64
                while o + 64 <= CD and cat[o] in (0x90, 0x91):
                    count, = struct.unpack_from("<H", cat, o + 2)
                    platform = cat[o + 1]
                    for i in range(count):
                        e = cat[o + 32 + 32 * i:o + 64 + 32 * i]
                        if platform == 0xEF and e[0] == 0x88:
                            efi = (struct.unpack_from("<I", e, 8)[0], struct.unpack_from("<H", e, 6)[0])
                    o += 32 + 32 * count
                if efi is None:
                    bad.append("El Torito has no UEFI entry")
                elif efi[0] * CD != esp["start"]:
                    bad.append(f"El Torito's UEFI entry starts at {efi[0] * CD:,}, the ESP at {esp['start']:,}")
                else:
                    print(f"    El Torito: BIOS (the message) and UEFI (the ESP, {efi[1]} sectors named)")
        # Against the stick image: the same system, byte for byte
        if raw:
            try:
                rg, rp = stick_parts(raw, arch)
            except (OSError, ValueError) as e:
                bad.append(str(e))
                rp = None
            if rp:
                for k, q in (("esp", esp), ("sig", sig), ("verity", ver), ("usr", usr)):
                    r = rp[k]
                    if (q["uuid"], q["name"], q["attrs"]) != (r["uuid"], r["name"], r["attrs"]):
                        bad.append(f"{k}: UUID, name or flags aren't the stick image's")
                    if k != "esp":
                        if q["size"] != r["size"]:
                            bad.append(f"{k}: {q['size']} bytes, the stick image's {r['size']}")
                        elif sha256_range(iso, q["start"], q["size"]) != sha256_range(raw, r["start"], r["size"]):
                            bad.append(f"{k}: its bytes aren't the stick image's")
                with tempfile.TemporaryDirectory(dir="/var/tmp") as work:
                    a, b = os.path.join(work, "a.img"), os.path.join(work, "b.img")
                    copy_range(raw, rp["esp"]["start"], rp["esp"]["size"], a)
                    copy_range(iso, esp["start"], esp["size"], b)
                    fa, fb = sorted(esp_files(a)), sorted(esp_files(b))
                    if fa != fb:
                        bad.append(f"the ESP's files aren't the stick's: {sorted(set(fa) ^ set(fb))[:6]}")
                    else:
                        for name in fa:
                            ha = subprocess.run(["mtype", "-i", a, "::" + name], env=mtools_env(), capture_output=True).stdout
                            hb = subprocess.run(["mtype", "-i", b, "::" + name], env=mtools_env(), capture_output=True).stdout
                            if hashlib.sha256(ha).digest() != hashlib.sha256(hb).digest():
                                bad.append(f"the ESP's {name} isn't the stick's")
                        print(f"    the same {len(fa)} start files, /usr partitions and UUIDs as {os.path.basename(raw)}")
    print(f"    {'fits' if size < GITHUB_LIMIT else 'does NOT fit'} in a GitHub release file (under 2 GiB)")
    for b in bad:
        print(f"  REFUSED: {b}", file=sys.stderr)
    return 1 if bad else 0


if __name__ == "__main__":
    a = sys.argv[1:]
    if len(a) == 6 and a[0] == "pack":
        sys.exit(pack(*a[1:]))
    elif len(a) in (2, 3) and a[0] == "check":
        sys.exit(check(*a[1:]))
    else:
        sys.exit(__doc__)
