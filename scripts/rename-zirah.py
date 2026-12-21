#!/usr/bin/env python3
"""Ferrix becomes Zirah (21 Dec 2026, the user: "Everything", inner names
too). One sweep over the repository's files that can run again: on another
branch (airpods-0.9.6), after a merge, or after new files came in with the
old name. It changes nothing a second time.

    scripts/rename-zirah.py            do it (files and paths)
    scripts/rename-zirah.py --check    only say what still says Ferrix

What it does, in order:
  1. Text in every file git knows (tracked, or new and not ignored), except
     pictures and other binary files and the notes of releases made under the
     old name (docs/release-notes/v0.9.0.md ... v0.9.5): Ferrix -> Zirah,
     ferrix -> zirah, FERRIX -> ZIRAH.
  2. Translations: the English side says Zirah; in Urdu, Arabic, Persian and
     Pashto the translated side gives the name in its own script (NATIVE),
     everywhere else Zirah.
  3. Paths: every file and folder whose name holds the old name is moved
     (git mv when git knows it), deepest first.

KEEP lists the few names that must stay as they are: the build machine and
its work folders, and the design notes' account of the rename.
"""
import json
import os
import re
import subprocess
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# The name in the languages written in Arabic script (the user, 21 Dec 2026:
# "keep زرہ ... when its Urdu, Arabic, Persian, Pashto", then "زره in
# ar/fa/ps"): Urdu ends the word with its own ہ (U+06C1); Arabic, Persian and
# Pashto with ه (U+0647). The first sweep wrote زرہ in all four, so in those
# three the Urdu spelling is turned into theirs too (ہ isn't one of their
# letters, so every زرہ there is the name).
NATIVE = {"ur": "زرہ", "ar": "زره", "fa": "زره", "ps": "زره"}
URDU_SPELLING = "زرہ"

# Files left as they are: what was published under the old name
SKIP_FILES = re.compile(r"^(docs/release-notes/v0\.9\.[0-5][^/]*\.md|scripts/rename-zirah\.py)$")
# Folders never touched (not ours, or generated elsewhere)
SKIP_DIRS = re.compile(r"(^|/)(\.git|node_modules|out|build|target)(/|$)")

# Strings that keep the old name: (regular expression, files it applies in or
# None for all, files it doesn't apply in or None), matched in the text before
# anything is replaced. Nothing is kept for computers on Ferrix 0.9.x (the
# user, 21 Dec 2026: "don't think about backward compatibility its not used
# by anyone"). The repository moves to shafqatu/Zirah and gets new release
# keys (the user, 21 Dec 2026), so only the build machine keeps the old name.
KEEP = [
    # The design notes' account of the rename itself
    (r'was called Ferrix|every Ferrix to|computers on Ferrix 0\.9\.x|keep "Ferrix"', r"^docs/design\.md$", None),
    # The build machine and its work folders (caches of many GB)
    (r"\bferrix-build\b", None, None),
    (r"/var/tmp/ferrix-(?:dev|wine)[\w.-]*", None, None),
    (r"/var/tmp/ferrix[\w.-]*", r"^(scripts/|Makefile$|mkosi/[^/]*\.conf$)", None),
]
KEEP = [(re.compile(t, re.M), re.compile(i) if i else None, re.compile(x) if x else None) for t, i, x in KEEP]

OLD = re.compile(r"ferrix", re.IGNORECASE)


def case_like(word, new="zirah"):
    if word.isupper():
        return new.upper()
    if word[0].isupper():
        return new[0].upper() + new[1:]
    return new


def swap(text, path=""):
    """Ferrix -> Zirah in the casing it had, keeping KEEP's strings."""
    held = []

    def hold(m):
        held.append(m.group(0))
        return f"\x00{len(held) - 1}\x00"
    for pat, inc, exc in KEEP:
        if (inc and not inc.search(path)) or (exc and exc.search(path)):
            continue
        text = pat.sub(hold, text)
    text = OLD.sub(lambda m: case_like(m.group(0)), text)
    return re.sub(r"\x00(\d+)\x00", lambda m: held[int(m.group(1))], text)


def files():
    out = subprocess.run(["git", "ls-files", "-z", "-c", "-o", "--exclude-standard"], cwd=ROOT,
                         check=True, capture_output=True).stdout.decode().split("\0")
    return sorted({f for f in out if f and not SKIP_DIRS.search(f) and os.path.isfile(os.path.join(ROOT, f))})


def is_text(data):
    return b"\0" not in data[:8192]


def translation_lang(path):
    m = re.match(r"src/language/translations/([a-zA-Z_]+)/[^/]+\.json$", path) or \
        re.match(r"website/help/words/([a-zA-Z_]+)\.json$", path)
    return m.group(1) if m else None


def new_text(path, text):
    lang = translation_lang(path)
    if lang is None:
        return swap(text, path)
    data = json.loads(text)
    native = NATIVE.get(lang.split("_")[0])
    # Written back the way it was laid out (indent and all), or not at all
    layout = next((i for i in (1, 2, 4, None) if json.dumps(data, indent=i, ensure_ascii=False) == text.rstrip("\n")), "none")
    if layout == "none":
        sys.exit(f"{path}: its layout isn't one json.dumps writes; change it by hand")

    def value(v):
        if isinstance(v, str):
            if native:
                v = v.replace("Ferrix", native)
                if native != URDU_SPELLING:
                    v = v.replace(URDU_SPELLING, native)
            return swap(v, path)
        if isinstance(v, dict):
            return {swap(k, path): value(x) for k, x in v.items()}
        if isinstance(v, list):
            return [value(x) for x in v]
        return v
    out = value(data)
    return json.dumps(out, indent=layout, ensure_ascii=False) + ("\n" if text.endswith("\n") else "")


def main():
    check = "--check" in sys.argv[1:]
    changed, left = 0, []
    for f in files():
        if SKIP_FILES.search(f):
            continue
        p = os.path.join(ROOT, f)
        data = open(p, "rb").read()
        if not is_text(data):
            continue
        try:
            text = data.decode("utf-8")
        except UnicodeDecodeError:
            continue
        lang = translation_lang(f)
        respell = lang and NATIVE.get(lang.split("_")[0], URDU_SPELLING) != URDU_SPELLING and URDU_SPELLING in text
        if not OLD.search(text) and not respell:
            continue
        new = new_text(f, text)
        if check:
            left.extend(f"{f}: {line.strip()[:120]}" for line in text.splitlines() if OLD.search(line))
            continue
        if new != text:
            open(p, "w", encoding="utf-8", newline="").write(new)
            changed += 1
        for line in new.splitlines():
            if OLD.search(line):
                left.append(f"{f}: {line.strip()[:120]}")
    moved = 0
    # Paths, deepest first, so a folder moves after what's in it
    paths = set()
    for f in files():
        parts = f.split("/")
        for i in range(len(parts)):
            if OLD.search(parts[i]) and not SKIP_FILES.search(f):
                paths.add("/".join(parts[:i + 1]))
    tracked = set(subprocess.run(["git", "ls-files", "-z"], cwd=ROOT, check=True, capture_output=True).stdout.decode().split("\0"))
    for old in sorted(paths, key=lambda s: -s.count("/")):
        head, name = os.path.split(old)
        new = os.path.join(head, swap(name, old))
        if new == old or not os.path.exists(os.path.join(ROOT, old)):
            continue
        if check:
            left.append(f"path: {old}")
            continue
        if os.path.exists(os.path.join(ROOT, new)):
            sys.exit(f"{new} is there already: move {old} by hand")
        if old in tracked or any(t.startswith(old + "/") for t in tracked):
            subprocess.run(["git", "mv", old, new], cwd=ROOT, check=True)
        else:
            os.rename(os.path.join(ROOT, old), os.path.join(ROOT, new))
        moved += 1
    if not check:
        print(f"{changed} files changed, {moved} paths moved")
    print(f"{len(left)} places still say Ferrix{' (kept on purpose: KEEP)' if not check else ''}")
    for line in left[:400]:
        print("  " + line)


if __name__ == "__main__":
    main()
