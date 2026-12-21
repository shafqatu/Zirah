#!/usr/bin/env python3
# Gathers the licence and notice files of every crate built into a Rust
# program, to ship with it: MIT, BSD, Apache-2.0 and most others ask that
# their notices travel with the program (legal check, 21 Dec 2026).
#
#   cargo-notices.py --manifest-path Cargo.toml [--package NAME] [--target TRIPLE] [--offline]
#                    (--dir OUT | --file OUT.txt)
#
# Walks Cargo's resolved graph from the package (normal and build
# dependencies, not dev ones), reads each crate's own folder (from the cargo
# registry or a vendor folder) and copies LICENSE*, COPYING*, NOTICE*,
# COPYRIGHT* and UNLICENSE* files; crates that build a C library they carry
# (*-sys, *-src) are searched three folders deep for those. --dir writes
# OUT/crates/NAME-VERSION/ and OUT/crates.txt; --file writes one text file
# (identical texts once, the rest pointing to it).
# A crate that ships no licence file is listed with its authors and its
# licence's standard text (scripts/notices/texts, from SPDX's licence list),
# added once at the end. Exits 1 when a crate has neither a licence file nor
# a licence in its Cargo.toml, or names a licence with no text there.
# The program's own workspace crates are left to its own LICENSE.
import argparse, hashlib, json, os, re, shutil, subprocess, sys

TEXTS = os.path.join(os.path.dirname(os.path.abspath(__file__)), "texts")
NAMES = re.compile(r"^(licen[cs]e|copying|notice|copyright|unlicense)", re.I)
SKIP_DIRS = {"target", ".git", "tests", "test", "benches", "examples", "docs", "doc"}


def licence_files(folder, deep):
    found = []
    for root, dirs, files in os.walk(folder):
        depth = os.path.relpath(root, folder).count(os.sep) + (0 if root == folder else 1)
        dirs[:] = [] if depth >= (3 if deep else 0) else sorted(d for d in dirs if d.lower() not in SKIP_DIRS)
        for f in sorted(files):
            if NAMES.match(f) and not f.endswith((".rs", ".py", ".sh", ".toml", ".json")):
                found.append(os.path.join(root, f))
    return found


def spdx_ids(expr):
    """The licence names in an SPDX expression ("MIT OR Apache-2.0", "MIT/Apache-2.0")."""
    ids = []
    for t in re.split(r"[\s()/]+", expr or ""):
        if t and t.upper() not in ("OR", "AND", "WITH") and t not in ids:
            ids.append(t)
    return ids


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("--manifest-path", required=True)
    ap.add_argument("--package")
    ap.add_argument("--target", help="only the crates built for this target triple")
    ap.add_argument("--offline", action="store_true", help="use only crates already downloaded")
    out = ap.add_mutually_exclusive_group(required=True)
    out.add_argument("--dir")
    out.add_argument("--file")
    a = ap.parse_args()

    cmd = ["cargo", "metadata", "--format-version", "1", "--locked", "--manifest-path", a.manifest_path]
    if a.offline:
        cmd.append("--offline")
    if a.target:
        cmd += ["--filter-platform", a.target]
    meta = json.loads(subprocess.run(cmd, check=True, capture_output=True, encoding="utf-8").stdout)
    pkgs = {p["id"]: p for p in meta["packages"]}
    members = set(meta["workspace_members"])
    nodes = {n["id"]: n for n in meta["resolve"]["nodes"]}
    if a.package:
        roots = [i for i in members if pkgs[i]["name"] == a.package]
        if not roots:
            sys.exit(f"No package {a.package} in the workspace")
    else:
        roots = [meta["resolve"]["root"]] if meta["resolve"].get("root") else sorted(members)

    seen, todo = set(), list(roots)
    while todo:
        i = todo.pop()
        if i in seen:
            continue
        seen.add(i)
        for d in nodes[i]["deps"]:
            if any(k.get("kind") in (None, "build") for k in d["dep_kinds"]):
                todo.append(d["pkg"])

    crates, missing = [], []
    for i in sorted(seen - members, key=lambda i: (pkgs[i]["name"], pkgs[i]["version"])):
        p = pkgs[i]
        folder = os.path.dirname(p["manifest_path"])
        deep = p["name"].endswith(("-sys", "-src")) or p.get("links")
        files = licence_files(folder, bool(deep))
        if p.get("license_file"):
            lf = os.path.join(folder, p["license_file"])
            if os.path.isfile(lf) and lf not in files:
                files.append(lf)
        lic = p.get("license") or ""
        if not files and not lic:
            missing.append(f'{p["name"]} {p["version"]}')
        if not files:
            for i in spdx_ids(lic):
                if i.endswith("-exception"):
                    continue
                if not os.path.isfile(os.path.join(TEXTS, f"{i}.txt")):
                    missing.append(f'{p["name"]} {p["version"]} (no text for {i} in scripts/notices/texts)')
        crates.append((p, folder, files, lic))
    standard = sorted({i for p, folder, files, lic in crates if not files for i in spdx_ids(lic)
                       if os.path.isfile(os.path.join(TEXTS, f"{i}.txt"))})

    if a.dir:
        base = os.path.join(a.dir, "crates")
        os.makedirs(base, exist_ok=True)
        with open(os.path.join(a.dir, "crates.txt"), "w", encoding="utf-8", newline="\n") as lst:
            for p, folder, files, lic in crates:
                lst.write(f'{p["name"]} {p["version"]} {lic or "(see its files)"}'
                          + (f' (authors: {", ".join(p["authors"])})' if p.get("authors") else "") + "\n")
                if files:
                    dest = os.path.join(base, f'{p["name"]}-{p["version"]}')
                    os.makedirs(dest, exist_ok=True)
                    for f in files:
                        rel = os.path.relpath(f, folder).replace(os.sep, "__")
                        shutil.copyfile(f, os.path.join(dest, rel))
            if standard:
                os.makedirs(os.path.join(a.dir, "standard"), exist_ok=True)
                for i in standard:
                    shutil.copyfile(os.path.join(TEXTS, f"{i}.txt"), os.path.join(a.dir, "standard", f"{i}.txt"))
    else:
        texts = {}
        with open(a.file, "w", encoding="utf-8", newline="\n") as o:
            o.write("Third-party code in this program: each crate (#### name version),\n"
                    "its licence, and its licence and notice files as the crate ships them.\n\n")
            for p, folder, files, lic in crates:
                o.write(f'#### {p["name"]} {p["version"]}  ({lic or "see below"})\n')
                if p.get("authors"):
                    o.write(f'Authors: {", ".join(p["authors"])}\n')
                if p.get("repository"):
                    o.write(f'{p["repository"]}\n')
                if not files:
                    o.write("The crate ships no licence file; its licence's text is at the end "
                            "(Standard licence texts).\n")
                for f in files:
                    try:
                        body = open(f, encoding="utf-8", errors="replace").read().strip()
                    except OSError:
                        continue
                    h = hashlib.sha256(re.sub(r"\s+", " ", body).encode()).hexdigest()
                    name = os.path.relpath(f, folder)
                    if h in texts:
                        o.write(f"\n--- {name}: the same text as {texts[h]}\n")
                    else:
                        texts[h] = f'{p["name"]} {p["version"]} ({name})'
                        o.write(f"\n--- {name}\n\n{body}\n")
                o.write("\n")
            if standard:
                o.write("#### Standard licence texts\n(for the crates above that ship no licence file; "
                        "from SPDX's licence list)\n")
                for i in standard:
                    body = open(os.path.join(TEXTS, f"{i}.txt"), encoding="utf-8").read().strip()
                    o.write(f"\n--- {i}\n\n{body}\n")
    print(f"{len(crates)} crates", file=sys.stderr)
    if missing:
        print("No licence file and no licence in Cargo.toml: " + ", ".join(missing), file=sys.stderr)
        sys.exit(1)


if __name__ == "__main__":
    main()
