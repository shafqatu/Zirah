#!/usr/bin/env python3
"""What a system add-on is made from: its inputs list (docs/design.md,
"Add-ons built only when their inputs change").

scripts/build-addon.sh writes one beside every add-on it makes
(addon-NAME_VERSION.inputs) and, before building one for a new version,
makes the list for that version and compares it with the last release's in
the channel folder. The same list means the same add-on: it is carried over
(its .json names the earlier files) and not built. Any difference, or any
line saying "unsure", and it is built as before. scripts/addon-inputs.sh
gathers what this reads, in the build VM, as root.

    addon-inputs.py make META          the list, from META's key=value lines
    addon-inputs.py same OLD NEW       exit 0 when both lists are the same
                                       and neither is unsure; else exit 3
                                       and say what differs
    addon-inputs.py previous DIR NAME VERSION [--or-same]
                                       the newest addon-NAME_V.json in DIR
                                       older than VERSION (or VERSION itself
                                       with --or-same): "V IMAGE" (nothing
                                       when there's none)
    addon-inputs.py carry PREV.json OUT.json VERSION LEVEL KERNEL
                                       OUT.json: PREV.json for VERSION,
                                       naming PREV's files ("image")
    addon-inputs.py record SHOW SIM    the packages record build-addon.sh
                                       writes (out/TARGET/packages/), for an
                                       add-on carried over
    addon-inputs.py tree DIR           the files and links under DIR (an
                                       add-on's root), "usr/…" a line
    addon-inputs.py tidy DIR           remove the lists whose .json is gone
    addon-inputs.py missing DIR VERSION
                                       "NAME IMAGE" for VERSION's add-ons
                                       carried over from files DIR lacks

The list is plain text, one input a line, in sections:
    zirah-addon-inputs FORMAT          (raise FORMAT and every add-on is built)
    addon/arch/level/debian/kernel     what it's for
    unsure WHY                         an input that couldn't be read
    source PATH SHA256 KIND            the repository files it's made from:
                                       its folder, the partition layout,
                                       build-addon.sh, and every /src/… path
                                       its scripts name (shell scripts
                                       without comments: a comment changes
                                       nothing). KIND: f644/f755, l (link),
                                       d755 (folder) or none
    package SET NAME VERSION ARCH      what apt installs for it (p: PACKAGES,
                                       k: kernel headers and DKMS_PACKAGES,
                                       b: BUILD_PACKAGES), exact versions
    base NAME:ARCH VERSION             the image's packages it needs: those
                                       its packages depend on, directly or
                                       through others; Debian's essential
                                       ones; and any its scripts name
    dpkg statoverride/diversion …      the image's stat overrides and
                                       diversions of the add-on's own files
    dpkg arch, alternatives SHA256     its other architectures, alternatives
    override PATH SHA256               the image's own copy of each file the
                                       add-on also has (caches made over the
                                       whole /usr, and files it would hide)
    tool NAME VERSION                  the build VM's tools that write it
    key KIND SHA256                    the certificates it's signed with
"""
import difflib
import hashlib
import json
import os
import re
import stat
import sys

FORMAT = "1"

NOT_INPUT = re.compile(r"(?m)^[ \t]*#[ \t]*inputs: not (/src/[^\s]*)")
SRC_REF = re.compile(r"(?<![\w./}-])/src(?=[/\s\"'`;)|&<>$]|$)(/[^\s\"'`;)|&<>$]*)?")


def vkey(v):
    return [int(x) for x in v.split(".")]


# ---------- the repository's files ----------

HEREDOC = re.compile(r"(?<!<)<<(-?)\s*(['\"]?)([A-Za-z_][A-Za-z0-9_]*)\2")


def shell_text(data):
    """A shell script as it runs: without comment lines, blank lines and the
    inputs blocks (# --- inputs --- … # --- end inputs ---, which only list
    and compare these lists and never touch an add-on), except inside
    here-documents, which are kept as they are"""
    out, end, skip = [], None, False
    for line in data.decode("utf-8", "surrogateescape").split("\n"):
        if end is not None:
            out.append(line)
            if (line.lstrip("\t") if end[0] else line) == end[1]:
                end = None
            continue
        s = line.strip()
        if s == "# --- inputs ---":
            skip = True
            continue
        if s == "# --- end inputs ---":
            skip = False
            continue
        if skip or not s or s.startswith("#"):
            continue
        out.append(line)
        m = HEREDOC.search(line)
        if m:
            end = (m.group(1) == "-", m.group(3))
    return "\n".join(out).encode("utf-8", "surrogateescape")


def is_script(rel):
    """Shell that build-addon.sh runs or sources (not files it copies into an add-on)"""
    parts = rel.split("/")
    if rel == "scripts/build-addon.sh" or (rel.startswith("scripts/") and rel.endswith(".sh")):
        return True
    return len(parts) == 4 and parts[:2] == ["mkosi", "addons"] and (parts[3].endswith(".sh") or parts[3] == "addon.conf")


def entry(root, rel):
    p = os.path.join(root, rel)
    try:
        st = os.lstat(p)
    except FileNotFoundError:
        return f"source {rel} - none"
    if stat.S_ISLNK(st.st_mode):
        return f"source {rel} {hashlib.sha256(os.readlink(p).encode()).hexdigest()} l"
    if stat.S_ISDIR(st.st_mode):
        return f"source {rel} - d{stat.S_IMODE(st.st_mode):o}"
    with open(p, "rb") as f:
        data = f.read()
    if is_script(rel):
        data = shell_text(data)
    return f"source {rel} {hashlib.sha256(data).hexdigest()} f{stat.S_IMODE(st.st_mode) & 0o755:o}"


def walk(root, rel):
    """rel and, for a folder, everything in it"""
    out = [rel]
    p = os.path.join(root, rel)
    if os.path.isdir(p) and not os.path.islink(p):
        for d, dirs, files in os.walk(p):
            dirs.sort()
            for n in sorted(dirs + files):
                out.append(os.path.relpath(os.path.join(d, n), root))
    return out


def src_refs(root, rel, unsure):
    """The repository paths a script names as /src/... (a path that goes on
    in a variable stands for everything it can be: PATH*)"""
    try:
        text = open(os.path.join(root, rel), encoding="utf-8", errors="surrogateescape").read()
    except OSError:
        return set()
    # "# inputs: not /src/PATH": a cache it checks itself (each file against
    # a checksum the add-on's own files pin), so not an input
    nots = [n.strip("/")[len("src/"):] for n in NOT_INPUT.findall(text)]
    out = set()
    for m in SRC_REF.finditer(text):
        line = text[text.rfind("\n", 0, m.start()) + 1:m.start()]
        if re.match(r"[ \t]*#[ \t]*inputs: not $", line):
            continue
        raw = m.group(1) or ""
        path = raw.strip("/")
        if not path:
            # (a compiler's -ffile-prefix-map=…=/src names it, doesn't read it)
            if not re.search(r"prefix-map=\S*=$", line):
                unsure.append(f"{rel} reads /src as a whole")
            continue
        if text[m.end():m.end() + 1] in ("$", '"', "'"):
            path += "/*" if raw.endswith("/") else "*"
        key = path.split("*")[0].rstrip("/")
        if any(key == n or key.startswith(n + "/") for n in nots):
            continue
        out.add(path)
    return out


def sources(root, name, conf_inputs):
    """The source lines, the unsure ones, and the scripts read"""
    import glob
    unsure = []
    own = f"mkosi/addons/{name}"
    paths = set(walk(root, own)) | set(walk(root, "mkosi/addons/repart.d")) | {"scripts/build-addon.sh"}
    # The scripts build-addon.sh runs or sources from the add-on's folder,
    # then every script they name through /src
    todo = sorted(f"{own}/{n}" for n in os.listdir(os.path.join(root, own)) if n.endswith(".sh") or n == "addon.conf")
    scanned, named = set(), set()
    refs = list(conf_inputs)
    while todo or refs:
        while refs:
            ref = refs.pop().strip("/")
            if not ref or ref in named:
                continue
            named.add(ref)
            if any(c in ref for c in "*?["):
                hits = sorted(os.path.relpath(h, root) for h in glob.glob(os.path.join(root, ref)))
            else:
                hits = [ref] if os.path.lexists(os.path.join(root, ref)) else []
            if not hits:
                paths.add(ref)   # (listed as none)
            for h in hits:
                for p in walk(root, h):
                    paths.add(p)
                    if p.endswith(".sh"):
                        todo.append(p)
        if todo:
            rel = todo.pop()
            if rel in scanned:
                continue
            scanned.add(rel)
            refs.extend(sorted(src_refs(root, rel, unsure)))
    return [entry(root, p) for p in sorted(paths)], unsure, scanned


# ---------- Debian packages ----------

def paragraphs(path):
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        for para in f.read().split("\n\n"):
            fields, key = {}, None
            for line in para.split("\n"):
                if not line:
                    continue
                if line[0] in " \t" and key:
                    fields[key] += "\n" + line
                elif ":" in line:
                    key, v = line.split(":", 1)
                    fields[key] = v.strip()
            if "Package" in fields:
                yield fields


def dep_names(value):
    """Every package name a Depends field names (all alternatives)"""
    out = []
    for group in (value or "").split(","):
        for alt in group.split("|"):
            alt = alt.strip()
            if not alt:
                continue
            n = re.split(r"[\s(\[<]", alt, maxsplit=1)[0]
            out.append(n.split(":", 1)[0])
    return out


INST = re.compile(r"^Inst (\S+)(?: \[([^\]]*)\])? \((\S+) .*\[([^\]]+)\]\)")
REMV = re.compile(r"^Remv (\S+)")


def simulated(path):
    """apt-get -s's output: [(name, version, arch, old)], [removed], errors"""
    inst, remv, errors = [], [], []
    with open(path, encoding="utf-8", errors="surrogateescape") as f:
        for line in f:
            line = line.rstrip("\n")
            m = INST.match(line)
            if m:
                inst.append((m.group(1).split(":", 1)[0], m.group(3), m.group(4), m.group(2) or ""))
                continue
            m = REMV.match(line)
            if m:
                remv.append(m.group(1))
            elif line.startswith("E:"):
                errors.append(line)
    return inst, remv, errors


def base_needs(status, show, inst_names, extra_names):
    """{name: (arch, version)} of the image's packages the add-on needs"""
    base, provides = {}, {}
    for p in paragraphs(status):
        if "install ok installed" not in p.get("Status", ""):
            continue
        base[p["Package"]] = p
        for v in dep_names(p.get("Provides")):
            provides.setdefault(v, set()).add(p["Package"])
    new = {}
    for p in show:
        new.setdefault(p["Package"], p)
        for v in dep_names(p.get("Provides")):
            provides.setdefault(v, set()).add(p["Package"])
    todo = list(inst_names) + [n for n, p in base.items() if p.get("Essential") == "yes"] + [n for n in extra_names if n in base]
    seen, need = set(), {}
    while todo:
        n = todo.pop()
        if n in seen:
            continue
        seen.add(n)
        rec = new.get(n) if n in new else base.get(n)
        if n in base:
            need[n] = (base[n].get("Architecture", ""), base[n]["Version"])
        for m in provides.get(n, ()):
            todo.append(m)
        if rec is None:
            continue
        for m in dep_names(rec.get("Depends")) + dep_names(rec.get("Pre-Depends")):
            todo.append(m)
    return need


# ---------- the image's files ----------

def file_hash(path):
    try:
        st = os.lstat(path)
    except FileNotFoundError:
        return None
    if stat.S_ISLNK(st.st_mode):
        return "link:" + hashlib.sha256(os.readlink(path).encode()).hexdigest()
    if stat.S_ISDIR(st.st_mode):
        return "folder"
    if not stat.S_ISREG(st.st_mode):
        return "special"
    h = hashlib.sha256()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def tree(d):
    out = []
    for root, dirs, files in os.walk(d):
        dirs.sort()
        for n in sorted(files + [x for x in dirs if os.path.islink(os.path.join(root, x))]):
            out.append(os.path.relpath(os.path.join(root, n), d))
    return sorted(out)


def listing_hash(d):
    """A folder's names, link targets and contents, as one SHA-256"""
    h = hashlib.sha256()
    if not os.path.isdir(d):
        return "none"
    for rel in tree(d):
        h.update(f"{rel} {file_hash(os.path.join(d, rel))}\n".encode())
    return h.hexdigest()


def dpkg_rules(dpkgdir, rels):
    """The image's stat overrides and diversions that touch the add-on's own
    files or their folders (dpkg applies them when it unpacks its packages;
    the others change nothing in it)"""
    mine = set(rels)
    for r in rels:
        parts = r.split("/")
        for i in range(1, len(parts)):
            mine.add("/".join(parts[:i]))

    def touches(path):
        p = path.strip().lstrip("/")
        if p.split("/")[0] in ("bin", "sbin", "lib", "lib32", "lib64", "libx32"):
            return p in mine or "usr/" + p in mine
        return p in mine

    out = []
    try:
        for line in open(os.path.join(dpkgdir, "statoverride"), encoding="utf-8", errors="surrogateescape"):
            f = line.split()
            if len(f) == 4 and touches(f[3]):
                out.append(f"dpkg statoverride {f[3]} {f[0]} {f[1]} {f[2]}")
            elif len(f) != 4 and f:
                out.append(f"unsure dpkg statoverride line {line.strip()[:80]}")
    except FileNotFoundError:
        pass
    try:
        lines = open(os.path.join(dpkgdir, "diversions"), encoding="utf-8", errors="surrogateescape").read().split("\n")
        if lines and lines[-1] == "":
            lines.pop()
        if len(lines) % 3:
            out.append("unsure dpkg diversions isn't in threes")
        for i in range(0, len(lines) - 2, 3):
            if touches(lines[i]) or touches(lines[i + 1]):
                out.append(f"dpkg diversion {lines[i]} {lines[i + 1]} {lines[i + 2]}")
    except FileNotFoundError:
        pass
    return out


# ---------- the list ----------

def make(meta_path):
    meta = {}
    for line in open(meta_path, encoding="utf-8"):
        if "=" in line:
            k, v = line.rstrip("\n").split("=", 1)
            meta[k] = v
    d = meta["dir"]
    head = [f"zirah-addon-inputs {FORMAT}", f"addon {meta['name']}", f"arch {meta['arch']}", f"level {meta['level']}",
            f"debian {meta.get('debian') or '-'}", f"kernel {meta['kernel']}"]
    if meta.get("mark"):
        head.append(f"mark {meta['mark']}")
    unsure = [f"unsure {u}" for u in meta.get("unsure", "").split(";") if u]
    src, u, scanned = sources(meta["root"], meta["name"], meta.get("inputs", "").split())
    unsure += [f"unsure {x}" for x in u]
    # What apt installs, set by set
    pkgs, show_names, inst_names = [], set(), set()
    for s in ("p", "k", "b"):
        f = os.path.join(d, f"sim-{s}.txt")
        if not os.path.exists(f):
            continue
        inst, remv, errors = simulated(f)
        if errors:
            unsure.append(f"unsure apt ({s}): {errors[0][:120]}")
        for n, v, a, old in inst:
            pkgs.append(f"package {s} {n} {v} {a}" + (f" was {old}" if old else ""))
            inst_names.add(n)
            show_names.add((n, v))
        for n in remv:
            pkgs.append(f"package {s} {n} removed")
    show = list(paragraphs(os.path.join(d, "show.txt"))) if os.path.exists(os.path.join(d, "show.txt")) else []
    have = {(p["Package"], p.get("Version")) for p in show}
    for n, v in sorted(show_names - have):
        unsure.append(f"unsure apt-cache show {n}={v} found nothing")
    if os.path.exists(os.path.join(d, "policy-nvidia-driver.txt")):
        cand = re.search(r"Candidate:\s*(\S+)", open(os.path.join(d, "policy-nvidia-driver.txt")).read())
        pkgs.append(f"download nvidia-driver {cand.group(1) if cand else 'none'}")
    # The image's packages it needs (and those its own scripts name)
    words = set()
    for rel in scanned:
        try:
            words |= set(re.findall(r"[a-z0-9][a-z0-9+.-]+", open(os.path.join(meta["root"], rel), errors="replace").read()))
        except OSError:
            pass
    words |= set(meta.get("base_inputs", "").split())
    need = base_needs(meta["status"], show, inst_names, words)
    base = [f"base {n}:{a} {v}" for n, (a, v) in sorted(need.items())]
    kpkg = need.get(f"linux-image-{meta['kernel']}")
    if kpkg is None:
        for p in paragraphs(meta["status"]):
            if p["Package"] == f"linux-image-{meta['kernel']}":
                kpkg = (p.get("Architecture", ""), p["Version"])
        base.append(f"base linux-image-{meta['kernel']}:{kpkg[0]} {kpkg[1]}" if kpkg else f"base linux-image-{meta['kernel']} none")
    dpkgdir = meta["dpkg"]
    rels = []
    if meta.get("tree"):
        rels = [r for r in open(meta["tree"], encoding="utf-8", errors="surrogateescape").read().split("\n") if r]
    image = [f"dpkg arch {file_hash(os.path.join(dpkgdir, 'arch')) or 'none'}",
             f"alternatives {listing_hash(os.path.join(meta['etc'], 'alternatives'))}"]
    image += dpkg_rules(dpkgdir, rels) if rels else [
        f"dpkg diversions {file_hash(os.path.join(dpkgdir, 'diversions')) or 'none'}",
        f"dpkg statoverride {file_hash(os.path.join(dpkgdir, 'statoverride')) or 'none'}"]
    # The image's own copies of the add-on's files
    over = []
    if meta.get("tree"):
        usr = meta["base_usr"]
        for rel in rels:
            if not rel.startswith("usr/") or rel.startswith("usr/lib/extension-release.d/"):
                continue
            h = file_hash(os.path.join(usr, rel[len("usr/"):]))
            if h is not None:
                over.append(f"override {rel} {h}")
    else:
        unsure.append("unsure no file list of the add-on")
    tools = []
    for line in open(os.path.join(d, "tools.txt"), encoding="utf-8"):
        f = line.split()
        if len(f) >= 2:
            tools.append(f"tool {f[0].split(':', 1)[0]} {f[1]}")
        elif len(f) == 1:
            tools.append(f"tool {f[0].split(':', 1)[0]} none")
    keys = [f"key secureboot {meta['cert']}", f"key mldsa {meta['mldsa']}"]
    lines = head + sorted(set(unsure)) + sorted(set(src)) + sorted(set(pkgs)) + base + sorted(image) + sorted(over) + sorted(set(tools)) + keys
    sys.stdout.write("\n".join(lines) + "\n")


def same(old, new):
    a = open(old, encoding="utf-8", errors="replace").read().splitlines()
    b = open(new, encoding="utf-8", errors="replace").read().splitlines()
    why = [x for x in a + b if x.startswith("unsure ")]
    if a == b and not why:
        return 0
    if why:
        print(f"    {why[0]}")
    shown = 0
    for line in difflib.unified_diff(a, b, lineterm="", n=0):
        if line.startswith(("---", "+++", "@@")):
            continue
        if shown == 20:
            print("    …")
            break
        print("    " + ("before: " if line[0] == "-" else "now:    ") + line[1:])
        shown += 1
    return 3


def previous(d, name, version, or_same):
    best = None
    if not os.path.isdir(d):
        return 0
    for f in os.listdir(d):
        m = re.match(r"^addon-" + re.escape(name) + r"_([0-9]+(?:\.[0-9]+)*)\.json$", f)
        if not m:
            continue
        v = m.group(1)
        if vkey(v) < vkey(version) or (or_same and v == version):
            if best is None or vkey(v) > vkey(best):
                best = v
    if best:
        j = json.load(open(os.path.join(d, f"addon-{name}_{best}.json")))
        img = str(j.get("image") or best)
        if not re.match(r"^[0-9]+(\.[0-9]+)*$", img):
            return 1
        print(best, img)
    return 0


def carry(prev, out, version, level, kernel):
    j = json.load(open(prev))
    for k in ("name", "rawSha256", "level", "size", "installedSize"):
        if not j.get(k):
            sys.exit(f"addon-inputs: {prev} has no {k}")
    if str(j["level"]) != level:
        sys.exit(f"addon-inputs: {prev} was made for level {j['level']}, this version is {level}")
    j["image"] = str(j.get("image") or j["version"])
    j["version"] = version
    j["kernel"] = kernel
    with open(out + ".new", "w") as f:
        json.dump(j, f, separators=(",", ":"))
    os.replace(out + ".new", out)


def record(show_path, sim_path):
    """Package Version source:Package source:Version of what apt installs (as dpkg-query writes it)"""
    inst, _, _ = simulated(sim_path)
    recs = {(p["Package"], p.get("Version")): p for p in paragraphs(show_path)}
    rows = []
    for n, v, _, _ in inst:
        p = recs.get((n, v), {})
        src = p.get("Source", n)
        m = re.match(r"^(\S+)(?:\s+\((\S+)\))?", src)
        rows.append(f"{n} {v} {m.group(1)} {m.group(2) or v}")
    sys.stdout.write("".join(r + "\n" for r in sorted(rows)))


def tidy(d):
    """Inputs lists whose add-on .json is gone (a withdrawn version's) go too"""
    names = set(os.listdir(d))
    for n in sorted(names):
        if n.startswith("addon-") and n.endswith(".inputs") and n[: -len(".inputs")] + ".json" not in names:
            os.remove(os.path.join(d, n))


def missing(d, version):
    """'NAME IMAGE' for each of VERSION's add-ons carried over from files
    that aren't in D"""
    names = set(os.listdir(d))
    for n in sorted(names):
        m = re.match(r"^addon-([a-z0-9-]+)_" + re.escape(version) + r"\.json$", n)
        if not m:
            continue
        img = str(json.load(open(os.path.join(d, n))).get("image") or version)
        if not re.match(r"^[0-9]+(\.[0-9]+)*$", img):
            sys.exit(f"addon-inputs: {n}: its image isn't a version")
        if img != version and f"addon-{m.group(1)}_{img}.raw.xz" not in names:
            print(m.group(1), img)


def main(argv):
    if len(argv) == 2 and argv[0] == "make":
        make(argv[1])
    elif len(argv) == 3 and argv[0] == "same":
        return same(argv[1], argv[2])
    elif len(argv) in (4, 5) and argv[0] == "previous":
        return previous(argv[1], argv[2], argv[3], len(argv) == 5 and argv[4] == "--or-same")
    elif len(argv) == 6 and argv[0] == "carry":
        carry(*argv[1:])
    elif len(argv) == 3 and argv[0] == "record":
        record(argv[1], argv[2])
    elif len(argv) == 2 and argv[0] == "tidy":
        tidy(argv[1])
    elif len(argv) == 3 and argv[0] == "missing":
        missing(argv[1], argv[2])
    elif len(argv) == 2 and argv[0] == "tree":
        sys.stdout.write("".join(r + "\n" for r in tree(argv[1])))
    else:
        print(__doc__, file=sys.stderr)
        return 2
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
