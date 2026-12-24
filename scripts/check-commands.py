#!/usr/bin/env python3
"""Every app's commands have a visible place ("make check-commands").

    scripts/check-commands.py [--all] [APP...]

Opens each compiled Zirah app off screen in the build VM (after make compile;
the build folder is ZIRAH_DEV_DIR, /var/tmp/ferrix-dev), with
ZIRAH_COMMANDS_DUMP set: the app base (src/common/commandbridge.h) writes its
windows' command lists (src/ui/CommandList.qml), every keyboard shortcut and
every button that names a command, then quits. The rules:

  - every key is a command in the list (a Shortcut whose keys no entry has fails,
    unless it's a key for moving about or one the app documents: KEYS below)
  - every button that names a command (its `command`) names one of the list
  - every command sits in a menu the list has
  - every app with a window has a list (only with --all, until every app is
    converted: without it, those just say "no command list")

APP: a folder of src/ or a desktop id's last part (notes, reader...). Exits 1
when a rule is broken.
"""
import concurrent.futures
import glob
import json
import os
import re
import shutil
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
VM = "ferrix-build"
DEV = os.environ.get("ZIRAH_DEV_DIR", "/var/tmp/ferrix-dev")

# Keys for moving about, in every app; and the menus' own keys (F10 opens the
# card, F1 Help: CommandList's Window and Help come with them)
MOVING = {"Up", "Down", "Left", "Right", "PgUp", "PgDown", "Home", "End", "Space", "Esc", "Tab", "Backtab", "Shift+Tab",
          "Return", "Enter", "Backspace", "F10", "F1"}
# Keys an app documents that are no command of their own (another key for one,
# opening a menu of the window's menu bar)
KEYS = {
    "notes": {"Alt+F": "opens File (F10 opens the whole card)", "Alt+E": "opens Edit", "Alt+O": "opens Format", "Alt+V": "opens View",
              "Ctrl+Y": "Redo's other key", "Ctrl+=": "Zoom In's other key", "Ctrl+Shift+E": "Ctrl+E backwards"},
    "dictionary": {"Ctrl+L": "Look Up a Word's other key", "/": "Look Up a Word's other key",
                   "Back": "the mouse's Back button", "Forward": "the mouse's Forward button"},
    "calculator": {"Ctrl+Q": "Close Window's other key (Ctrl+W)"},
    "downloads": {"Ctrl+L": "Add Links…'s other key"},
    "controlpanel": {"Back": "the keyboard's Back key, as Alt+Left"},
    "help": {"Ctrl+L": "Search Help's other key (as in a browser)"},
    "store": {"Ctrl+R": "Refresh's other key (F5)"},
    "networkmonitor": {"Ctrl+R": "Refresh's other key (F5)"},
    "video": {"K": "Play/Pause's other key (Space), as on video sites", "F11": "Full Screen's other key (F)"},
    "weather": {"Ctrl+R": "Refresh's other key (F5)"},
    "passwords": {"Ctrl+Q": "Close Window's other key (Ctrl+W)"},
    "jobs": {"Ctrl+R": "Refresh's other key (F5)"},
    "lockers": {"Ctrl+R": "Refresh's other key (F5)", "Back": "the keyboard's Back key, as Alt+Left"},
    "pictures": {"S": "Find by What's in It's other key", "=": "Zoom In's other key (+)", "Ctrl++": "Zoom In's other key (+)",
                 "Ctrl+-": "Zoom Out's other key (-)", "0": "Fit to Window's other key (F)", "Ctrl+L": "Slideshow's other key (F5)",
                 "Ctrl+Y": "Redo's other key (editing)"},
    "paint": {"Ctrl+Y": "Redo's other key", "Ctrl+D": "Select Nothing's other key", "Ctrl+=": "Zoom In's other key"},
    "terminal": {"Ctrl++": "Zoom In's other key (Actions.js)"},
}
# What an app opens with for the check, so its lists are whole ({md}: a Markdown file)
ARGS = {"notes": ["{md}"], "friend": ["--give"],   # (zirah-friend alone asks the desktop; --give is its own window)
        # (Screenshot has no window of its own: its editor, on a picture; Pictures with one open)
        "screenshot": ["--edit", os.path.join(ROOT, "branding", "wallpapers", "renders", "gray-lake.png")],
        "pictures": [os.path.join(ROOT, "branding", "wallpapers", "renders", "gray-lake.png")]}


def in_vm():
    """On the Mac: run this again inside the build VM."""
    cmd = ["limactl", "shell", "--workdir", ROOT, VM, "--", "env", "ZIRAH_DEV_DIR=" + DEV,
           "python3", os.path.join(ROOT, "scripts", "check-commands.py")] + sys.argv[1:]
    return subprocess.call(cmd, stdin=subprocess.DEVNULL)


def apps():
    """{short name: (desktop id, program name)} of Zirah's own apps (one per program)."""
    found, programs = {}, set()
    for path in sorted(glob.glob(os.path.join(ROOT, "src", "**", "org.zirah.*.desktop*"), recursive=True)):
        name = os.path.basename(path)
        desktop_id = re.sub(r"\.desktop(\.in)?$", "", name)
        if not re.fullmatch(r"org\.zirah\.[A-Za-z]+", desktop_id):
            continue
        with open(path, encoding="utf-8") as f:
            text = f.read()
        head = text.split("\n[Desktop Action", 1)[0]
        exe = re.search(r"^Exec=(\S+)", head, re.M)
        if not exe or re.search(r"^NoDisplay=true", head, re.M) or re.search(r"^Type=(?!Application)", head, re.M):
            continue
        program = os.path.basename(exe.group(1))
        short = desktop_id[len("org.zirah."):].lower()
        if program in programs or short in found:
            continue
        programs.add(program)
        found[short] = (desktop_id, program)
    return found


def find_program(name):
    for dirpath, dirnames, filenames in os.walk(DEV):
        dirnames[:] = [d for d in dirnames if d not in ("qtpriv", "CMakeFiles", "test-logs")]
        if name in filenames:
            path = os.path.join(dirpath, name)
            if os.access(path, os.X_OK) and os.path.isfile(path):
                return path
    return None


def run_app(short, program, work):
    """Open it off screen; its dump, or None."""
    home = os.path.join(work, short)
    run = os.path.join(home, ".run")
    for d in (home, run, os.path.join(home, ".config", "zirah"), os.path.join(home, "Documents")):
        os.makedirs(d, exist_ok=True)
    os.chmod(run, 0o700)
    with open(os.path.join(home, ".config", "zirah", "shell.json"), "w") as f:
        f.write('{"theme":"Frosted","reduceMotion":true}')
    md = os.path.join(home, "Documents", "Check.md")
    with open(md, "w") as f:
        f.write("# A heading\n\nSome **words** and a [link](https://example.org).\n")
    dump = os.path.join(work, short + ".json")
    env = dict(os.environ, HOME=home, XDG_RUNTIME_DIR=run, XDG_CONFIG_HOME=os.path.join(home, ".config"),
               XDG_DATA_HOME=os.path.join(home, ".local", "share"), QT_QPA_PLATFORM="offscreen",
               QT_QUICK_BACKEND="software", ZIRAH_COMMANDS_DUMP=dump, ZIRAH_COMMANDS_DELAY="2500")
    args = [a.replace("{md}", md) for a in ARGS.get(short, [])]
    with open(os.path.join(work, short + ".log"), "w") as log:
        subprocess.call(["timeout", "20", "dbus-run-session", "--", program] + args, env=env, cwd=home,
                        stdin=subprocess.DEVNULL, stdout=log, stderr=subprocess.STDOUT)
    try:
        with open(dump, encoding="utf-8") as f:
            return json.load(f)
    except (OSError, ValueError):
        return None


def check(short, dump):
    """(commands, per-menu counts, [faults]) of one app's dump."""
    faults, counts, ids, keys, total = [], [], set(), set(), 0
    lists = dump.get("lists", [])
    for one in lists:
        titles = {m.get("id"): m.get("title", m.get("id")) for m in one.get("menus", [])}
        per = {}
        for e in one.get("entries", []):
            if e.get("separator") or not e.get("id"):
                continue
            total += 1 + len(e.get("submenu", []))
            ids.add(e["id"])
            ids.update(e.get("submenu", []))
            if e.get("keys"):
                keys.add(e["keys"].lower())
            if e.get("menu") not in titles:
                faults.append("%-16s in a menu the list hasn't (%s)" % (e["id"], e.get("menu") or "none"))
            else:
                per[e["menu"]] = per.get(e["menu"], 0) + 1 + len(e.get("submenu", []))
        if not counts:
            counts = ["%s %d" % (titles[m], per.get(m, 0)) for m in titles]
    allowed = {k.lower() for k in MOVING} | {k.lower() for k in KEYS.get(short, {})}
    seen = set()
    for s in dump.get("shortcuts", []):
        seqs = [q for q in s.get("sequences", []) if q]
        if not seqs or any(q.lower() in keys or q.lower() in allowed for q in seqs):
            continue
        what = " / ".join(seqs)
        if what not in seen:
            seen.add(what)
            faults.append("%-16s key with no command in the list" % what)
    for b in dump.get("buttons", []):
        if b.get("id") not in ids and ("button " + b.get("id", "")) not in seen:
            seen.add("button " + b.get("id", ""))
            faults.append("%-16s button names no command of the list" % b.get("id"))
    return total, counts, faults


def main():
    argv = sys.argv[1:]
    strict = "--all" in argv
    wanted = [a.lower() for a in argv if not a.startswith("-")]
    if not os.path.isdir(DEV) and shutil.which("limactl"):
        return in_vm()
    if not os.path.isdir(DEV):
        print("No build folder %s: make compile first" % DEV, file=sys.stderr)
        return 2
    known = apps()
    if wanted:
        unknown = [w for w in wanted if w not in known]
        if unknown:
            print("Not an app: %s (one of: %s)" % (" ".join(unknown), " ".join(sorted(known))), file=sys.stderr)
            return 2
        known = {k: v for k, v in known.items() if k in wanted}
    work = tempfile.mkdtemp(prefix="check-commands-")
    todo, missing = {}, []
    for short, (desktop_id, name) in known.items():
        program = find_program(name)
        if program:
            todo[short] = program
        else:
            missing.append(short)
    with concurrent.futures.ThreadPoolExecutor(max_workers=4) as pool:
        dumps = dict(zip(todo, pool.map(lambda s: run_app(s, todo[s], work), todo)))

    apps_n = commands_n = bad_n = 0
    for short in sorted(dumps):
        dump = dumps[short]
        if dump is None:
            print("%-12s didn't open (its output: %s.log)" % (short, os.path.join(work, short)))
            if strict:
                bad_n += 1
            continue
        if dump.get("windows", 0) == 0:
            print("%-12s no window off screen" % short)
            continue
        apps_n += 1
        if not dump.get("lists"):
            print("%-12s no command list" % short)
            if strict:
                bad_n += 1
            continue
        total, counts, faults = check(short, dump)
        commands_n += total
        bad_n += len(faults)
        print("%-12s %3d commands   %s" % (short, total, " · ".join(counts) if faults else "✓"))
        for f in faults:
            print("  ✗ " + f)
    if missing:
        print("(not built here: %s)" % " ".join(sorted(missing)))
    ok = bad_n == 0
    print("%d apps · %s commands · %d without a place        %s" % (apps_n, format(commands_n, ",").replace(",", " "), bad_n,
                                                                  "PASS" if ok else "FAIL"))
    if ok:
        shutil.rmtree(work, ignore_errors=True)
    else:
        print("(what each app said: %s)" % work)
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
