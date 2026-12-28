#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Make Zirah's list of games with anti-cheat, for "Will it play?" and the
card a game shows when its makers keep Linux out of online play.

Source: AreWeAntiCheatYet's games.json (MIT, https://areweanticheatyet.com,
https://github.com/AreWeAntiCheatYet/AreWeAntiCheatYet), pinned to a commit
and checked by its SHA-256, so a build always makes the same file. Before a
release: run `make anticheat-list REFRESH=1` (looks up the newest commit,
prints the new pin for the two lines below) and commit the result.

Output: src/games/data/anticheat.json, smaller than the source (no logos,
links or update history), read by src/games/anticheat.cpp.

Usage: scripts/anticheat-list.py [--refresh] [SOURCE_JSON]
   with SOURCE_JSON: use that file instead of downloading (it must match the
   pinned SHA-256 unless --refresh is given).
"""
import hashlib
import json
import os
import subprocess
import sys
import tempfile

COMMIT = "5e711e4ef336cbad6b03d25913aa0213db515461"   # its newest on 28 Dec 2026 (committed 18 Dec)
PIN_SHA256 = "0814988b0dee11b00525814cea2fd75be5e61f425834822b688b75f5711ac5ad"
REPO = "AreWeAntiCheatYet/AreWeAntiCheatYet"
UA = "Zirah-build https://github.com/shafqatu/Zirah"
ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "games", "data", "anticheat.json")
STATUSES = {"Supported", "Running", "Planned", "Broken", "Denied"}


def fetch(url, dest):
    subprocess.run(["curl", "-fsSL", "--proto", "=https", "-A", UA, "-o", dest, url], check=True)


def newest_commit(tmp):
    p = os.path.join(tmp, "head.json")
    fetch(f"https://api.github.com/repos/{REPO}/commits/HEAD", p)
    d = json.load(open(p, encoding="utf-8"))
    return d["sha"], d["commit"]["committer"]["date"][:10]


def short(text, n=180):
    text = " ".join(str(text).split())
    return text if len(text) <= n else text[: n - 1].rstrip() + "…"


def trim(games, commit, date):
    out = []
    for g in games:
        status = g.get("status")
        if status not in STATUSES or not g.get("name"):
            continue
        ids = g.get("storeIds") or {}
        row = {
            "name": short(g["name"], 120),
            "slug": str(g.get("slug", ""))[:120],
            "status": status,
            "anticheats": [short(a, 60) for a in (g.get("anticheats") or [])][:6],
        }
        if g.get("native"):
            row["native"] = True
        if str(ids.get("steam", "")).isdigit():
            row["steam"] = str(ids["steam"])
        # Epic's ids are {namespace, slug}: the slug, which Heroic's legendary
        # launches some games by ("Fortnite"; anticheat.cpp ignores case); the
        # others are found by their names
        epic = ids.get("epic")
        epic = epic.get("slug") if isinstance(epic, dict) else epic
        if isinstance(epic, str) and epic:
            row["epic"] = epic[:120]
        notes = g.get("notes") or []
        if notes and isinstance(notes[0], list) and notes[0]:
            row["note"] = short(notes[0][0])
        changed = str(g.get("dateChanged", ""))[:10]
        if len(changed) == 10:
            row["changed"] = changed
        out.append(row)
    out.sort(key=lambda r: r["name"].casefold())
    return {
        "source": "AreWeAntiCheatYet (MIT), https://areweanticheatyet.com",
        "commit": commit,
        "date": date,
        "games": out,
    }


def main(argv):
    refresh = "--refresh" in argv
    args = [a for a in argv if not a.startswith("--")]
    commit, date = COMMIT, "2026-12-18"
    with tempfile.TemporaryDirectory() as tmp:
        if refresh:
            commit, date = newest_commit(tmp)
        src = args[0] if args else os.path.join(tmp, "games.json")
        if not args:
            fetch(f"https://raw.githubusercontent.com/{REPO}/{commit}/games.json", src)
        data = open(src, "rb").read()
        digest = hashlib.sha256(data).hexdigest()
        if not refresh and digest != PIN_SHA256:
            sys.exit(f"games.json's SHA-256 is {digest}, not the pinned {PIN_SHA256}: "
                     "run with --refresh to take a new list on purpose")
        games = json.loads(data.decode("utf-8"))
        if not isinstance(games, list):
            sys.exit("games.json is not a list")
        result = trim(games, commit, date)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    tmp_out = OUT + ".new"
    with open(tmp_out, "w", encoding="utf-8") as f:
        json.dump(result, f, ensure_ascii=False, separators=(",", ":"), indent=None)
        f.write("\n")
    os.replace(tmp_out, OUT)
    print(f"{OUT}: {len(result['games'])} games from {commit[:12]} ({date})")
    if refresh:
        print(f'New pin: COMMIT = "{commit}"  PIN_SHA256 = "{digest}"')


if __name__ == "__main__":
    main(sys.argv[1:])
