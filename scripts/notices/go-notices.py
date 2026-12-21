#!/usr/bin/env python3
# Gathers the licence and notice files of every Go module built into a
# program, and Go's own (its standard library is in every Go program), to
# ship with it (legal check, 21 Dec 2026).
#
#   go-notices.py PROGRAM --modcache DIR --goroot DIR --dir OUT
#
# Reads the module list Go writes into the program (what `go version -m`
# shows; a replaced module counts as its replacement), finds each module in
# the module cache and copies LICENSE*, COPYING*, NOTICE*, COPYRIGHT*,
# PATENTS* and UNLICENSE* files from its top folder to OUT/modules/PATH/.
# Writes OUT/modules.txt and OUT/LICENSE-Go. Exits 1 when a module has none.
import argparse, glob, os, re, shutil, subprocess, sys

NAMES = re.compile(r"^(licen[cs]e|copying|notice|copyright|patents|unlicense)", re.I)


def modules(program):
    try:
        text = subprocess.run(["go", "version", "-m", program], check=True, capture_output=True, encoding="utf-8", errors="replace").stdout
        lines = [l.strip().split("\t") for l in text.splitlines()]
    except (OSError, subprocess.CalledProcessError):
        # no Go at hand: the module list is plain text inside the program
        data = open(program, "rb").read()
        lines = [l.decode().split("\t") for l in re.findall(rb"(?:dep|=>)\t[^\t\n]+\t[^\t\n]*(?:\t[^\t\n]*)?", data)]
    out, pending = [], None
    for f in lines:
        if not f:
            continue
        if f[0] == "dep":
            if pending:
                out.append(pending)
            pending = (f[1], f[2] if len(f) > 2 else "")
        elif f[0] == "=>" and pending:
            pending = (f[1], f[2] if len(f) > 2 else "")
    if pending:
        out.append(pending)
    return [m for m in out if m[1]]   # a replacement by a local folder has no version


def escape(path):
    return re.sub(r"[A-Z]", lambda m: "!" + m.group(0).lower(), path)


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("program")
    ap.add_argument("--modcache", required=True)
    ap.add_argument("--goroot", required=True)
    ap.add_argument("--dir", required=True)
    a = ap.parse_args()
    os.makedirs(a.dir, exist_ok=True)
    # Go's licence (its standard library and runtime are in every Go program):
    # GOROOT's, or the Debian package's copyright file when GOROOT has none
    golic = [os.path.join(a.goroot, "LICENSE")] + sorted(glob.glob("/usr/share/go-*/LICENSE")) \
        + sorted(glob.glob("/usr/share/doc/golang-*-src/copyright")) + sorted(glob.glob("/usr/share/doc/golang-*-go/copyright"))
    golic = [f for f in golic if os.path.isfile(f)]
    if not golic:
        sys.exit(f"No licence of Go itself in {a.goroot} or /usr/share/doc/golang-*")
    shutil.copyfile(golic[0], os.path.join(a.dir, "LICENSE-Go"))
    patents = os.path.join(os.path.dirname(golic[0]), "PATENTS")
    if os.path.isfile(patents):
        shutil.copyfile(patents, os.path.join(a.dir, "PATENTS-Go"))
    missing = []
    mods = modules(a.program)
    with open(os.path.join(a.dir, "modules.txt"), "w", encoding="utf-8", newline="\n") as lst:
        for path, ver in mods:
            lst.write(f"{path} {ver}\n")
            folder = os.path.join(a.modcache, f"{escape(path)}@{escape(ver)}")
            files = sorted(f for f in os.listdir(folder) if NAMES.match(f) and os.path.isfile(os.path.join(folder, f))) if os.path.isdir(folder) else []
            if not files:
                missing.append(f"{path}@{ver}")
                continue
            dest = os.path.join(a.dir, "modules", path)
            os.makedirs(dest, exist_ok=True)
            for f in files:
                shutil.copyfile(os.path.join(folder, f), os.path.join(dest, f))
    print(f"{len(mods)} modules", file=sys.stderr)
    if missing:
        print("No licence file in: " + ", ".join(missing), file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
