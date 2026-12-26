#!/usr/bin/env python3
"""Checks that the build VM's own compiler, assembler, linker and strip make
what the x86-64 image's own, emulated, ones make.

mkosi/mkosi.build swaps them in for an x86-64 image built on the arm64 build
VM (docs/design.md, "x86-64 compiled natively"). Each swapped program is a
small script that starts the VM's copy, or the image's own (NAME.x86) when
ZIRAH_EMULATED_TOOLS is set, so the same command can be run both ways.

The same compiler on another host doesn't always make the same bytes: GCC
14.2.0-19 built for arm64 picks other registers than the one built for
x86-64 in about 4 % of Zirah's objects (the same preprocessed text gives a
swapped %r12/%r14 in a cmov, for one). So an object passes when it is the
same, or when it differs only inside its sections: the same preprocessed
text, the same sections, symbols and relocations (outside debug data) and
the same .note sections (CET marks). Links and strips, from the same input,
must make the same bytes.

  check.py early           (mkosi.build, before the build) the image's c++,
                           cc, as, ld and strip are the ones swapped, and a
                           small C and C++ program, its macros, #include
                           folders, link and strip pass both ways
  check.py build DIR JOBS  (mkosi.build.chroot, after the build) eight of the
                           build's own objects, one of its programs and that
                           program stripped pass both ways

With ZIRAH_NATIVE_VERIFY=all (mkosi --environment=) "build" also makes again
natively every object and program in DIR that this build left as it was,
which the emulated tools made in an earlier build, and compares them: the
check to run once when the VM's or the image's GCC or binutils change.
Objects that differ are kept in DIR/zirah-native-differ/ (native copies).

Runs inside the image's build overlay (mkosi-chroot or mkosi.build.chroot),
with the image's own Python. Any other difference stops the build.
"""

import collections
import json
import os
import re
import resource
import shutil
import struct
import subprocess
import sys
import tempfile
import threading
import time
from concurrent.futures import ThreadPoolExecutor

NATIVE = "/usr/lib/zirah-native"
LIBEXEC = "/usr/libexec/gcc/x86_64-linux-gnu/14"
EMULATED = dict(os.environ, ZIRAH_EMULATED_TOOLS="1")
NATIVE_ENV = {k: v for k, v in os.environ.items() if k != "ZIRAH_EMULATED_TOOLS"}
# The same hardening as Zirah's own programs (src/CMakeLists.txt, ZIRAH_HARDEN)
HARD = ["-O2", "-g", "-fstack-protector-strong", "-fstack-clash-protection",
        "-D_FORTIFY_SOURCE=3", "-fcf-protection=full", "-Wformat", "-Werror=format-security"]

C_TEST = r"""
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
struct point { double x, y; };
static int by_x(const void *a, const void *b)
{
    const struct point *p = a, *q = b;
    return (p->x > q->x) - (p->x < q->x);
}
double spread(const char *text, size_t n)
{
    struct point pts[16];
    char buf[64];
    for (size_t i = 0; i < 16; i++) {
        pts[i].x = sin((double)i * n) * 100.0;
        pts[i].y = cos((double)i) * strlen(text);
    }
    qsort(pts, 16, sizeof pts[0], by_x);
    snprintf(buf, sizeof buf, "%s:%zu", text, n);
    memcpy(buf + 1, text, strlen(text) < 32 ? strlen(text) : 32);
    return pts[15].x - pts[0].x + buf[0];
}
"""

CXX_TEST = r"""
#include <algorithm>
#include <cstdio>
#include <functional>
#include <map>
#include <memory>
#include <stdexcept>
#include <string>
#include <vector>
namespace {
struct shape {
    virtual ~shape() = default;
    virtual double area() const = 0;
};
struct square final : shape {
    explicit square(double s) : side(s) {}
    double area() const override { return side * side; }
    double side;
};
thread_local int calls = 0;
std::map<std::string, std::function<double(double)>> table = {
    {"square", [](double s) { return square(s).area(); }},
    {"twice", [](double s) { return s * 2; }},
};
}
int main(int argc, char **argv)
{
    std::vector<std::unique_ptr<shape>> shapes;
    for (int i = 0; i < argc + 3; i++)
        shapes.push_back(std::make_unique<square>(i * 1.5));
    std::sort(shapes.begin(), shapes.end(), [](auto &a, auto &b) { return a->area() > b->area(); });
    std::string name = argc > 1 ? argv[1] : "square";
    try {
        double total = table.at(name)(shapes.front()->area());
        calls++;
        std::printf("%s %.2f %d\n", name.c_str(), total, calls);
    } catch (const std::out_of_range &e) {
        std::fprintf(stderr, "no %s: %s\n", name.c_str(), e.what());
        return 1;
    }
    return 0;
}
"""


def fail(message):
    print(f"native tools: {message}", file=sys.stderr)
    print("native tools: (an image can still be built with all of it emulated, which takes hours:"
          " ZIRAH_X86_EMULATED=1 scripts/build.sh …)", file=sys.stderr)
    sys.exit(1)


def sh(command, cwd, env):
    """Runs a build command as ninja does; its output if it fails"""
    p = subprocess.run(["/bin/sh", "-c", command], cwd=cwd, env=env,
                       stdout=subprocess.PIPE, stderr=subprocess.STDOUT, text=True)
    return None if p.returncode == 0 else (p.stdout.strip() or f"exit {p.returncode}")


def must(command, cwd, env, what):
    err = sh(command, cwd, env)
    if err is not None:
        fail(f"{what} failed ({'emulated' if env is EMULATED else 'native'}): {command}\n{err[-3000:]}")


def same_file(a, b):
    if os.path.getsize(a) != os.path.getsize(b):
        return False
    with open(a, "rb") as f, open(b, "rb") as g:
        while True:
            x, y = f.read(1 << 20), g.read(1 << 20)
            if x != y:
                return False
            if not x:
                return True


def elf(path):
    """An ELF64 x86-64 relocatable object: its sections (name, header,
    contents), symbols and relocations"""
    data = open(path, "rb").read()
    if data[:4] != b"\x7fELF" or data[4] != 2 or data[5] != 1:
        raise ValueError(f"{path} isn't a 64-bit little-endian ELF file")
    shoff, = struct.unpack_from("<Q", data, 0x28)
    shentsize, shnum, shstrndx = struct.unpack_from("<HHH", data, 0x3A)
    heads = [struct.unpack_from("<IIQQQQIIQQ", data, shoff + i * shentsize) for i in range(shnum)]
    names_at = heads[shstrndx][4]
    def cstr(at):
        return data[at:data.index(b"\0", at)].decode()
    secs = []
    for h in heads:
        name, kind, flags, _, off, size, link, info, align, entsize = h
        body = b"" if kind == 8 else data[off:off + size]  # SHT_NOBITS
        secs.append((cstr(names_at + name), kind, flags, link, info, align, entsize, body))
    syms = []
    for sec in secs:
        if sec[1] == 2:  # SHT_SYMTAB
            strtab = heads[sec[3]][4]
            body = sec[7]
            for i in range(0, len(body), 24):
                name, info, other, shndx, _, _ = struct.unpack_from("<IBBHQQ", body, i)
                where = secs[shndx][0] if 0 < shndx < len(secs) else {0: "UND", 0xFFF1: "ABS", 0xFFF2: "COM"}.get(shndx, shndx)
                syms.append((cstr(strtab + name), info, other, where))
    relocs = []
    for sec in secs:
        if sec[1] == 4:  # SHT_RELA
            target = secs[sec[4]][0]
            if target.startswith(".debug"):
                continue
            body = sec[7]
            for i in range(0, len(body), 24):
                _, info, _ = struct.unpack_from("<QQq", body, i)
                s = syms[info >> 32] if info >> 32 < len(syms) else None
                relocs.append((target, info & 0xFFFFFFFF, s and (s[0], s[1], s[3])))
    return secs, syms, relocs


def object_difference(a, b):
    """None when two objects agree in everything but section contents (or are
    the same); otherwise what differs. Also the sections whose contents do."""
    sa, ya, ra = elf(a)
    sb, yb, rb = elf(b)
    if [s[:7] for s in sa] != [s[:7] for s in sb]:
        names = [s[0] for s in sa], [s[0] for s in sb]
        return f"other sections: {sorted(set(names[0]) ^ set(names[1]))[:10] or 'their kinds, flags or order'}", []
    if collections.Counter(ya) != collections.Counter(yb):
        d = (collections.Counter(ya) - collections.Counter(yb)) + (collections.Counter(yb) - collections.Counter(ya))
        return f"other symbols: {sorted(str(k[0]) for k in d)[:10]}", []
    if collections.Counter(ra) != collections.Counter(rb):
        return "other relocations", []
    for x, y in zip(sa, sb):
        if x[0].startswith(".note") and x[7] != y[7]:
            return f"another {x[0]}", []
    rela = {x[0] for x in sa if x[1] == 4}
    return None, [x[0] for x, y in zip(sa, sb) if x[7] != y[7] and x[0] not in rela]


def kind_of(section):
    """.text._ZN… and the like as .text"""
    for k in (".text", ".rodata", ".data.rel.ro", ".data", ".bss", ".debug_", ".eh_frame", ".gcc_except_table"):
        if section.startswith(k):
            return k.rstrip("_") if k != ".debug_" else section
    return section


MARKER_FLAG_4 = re.compile(r'^(# \d+ "(?:[^"\\]|\\.)*")((?: [1-4])*)$', re.M)


def preprocessed(command, out, cwd, env, what):
    """The compile's preprocessed text. Line markers lose flag 4 ("implicitly
    extern C"): the VM's compiler sees the image's C++ headers in an
    -idirafter folder, which GCC marks so; Linux ignores it (no implicit
    extern C), and nothing of it reaches an object."""
    must(with_output(command, "-o", out).replace(f" -o {out}", f" -E -o {out}", 1), cwd, env, what)
    with open(out, errors="surrogateescape") as f:
        text = f.read()
    return MARKER_FLAG_4.sub(lambda m: m.group(1) + m.group(2).replace(" 4", ""), text)


def source_difference(command, cwd, tmp, what):
    """None when both ways preprocess a compile to the same text, else where not"""
    command = with_output(command, "-MF", f"{tmp}/dep.d") if " -MF " in command else command
    a = preprocessed(command, f"{tmp}/native.i", cwd, NATIVE_ENV, what)
    b = preprocessed(command, f"{tmp}/emulated.i", cwd, EMULATED, what)
    for f in ("native.i", "emulated.i", "dep.d"):
        if os.path.exists(f"{tmp}/{f}"):
            os.remove(f"{tmp}/{f}")
    if a == b:
        return None
    la, lb = a.splitlines(), b.splitlines()
    i = next((i for i, (x, y) in enumerate(zip(la, lb)) if x != y), min(len(la), len(lb)))
    return f"other source than the image's compiler from line {i + 1}: {la[i:i + 1]} against {lb[i:i + 1]}"


def same_source(command, cwd, tmp, what):
    problem = source_difference(command, cwd, tmp, what)
    if problem:
        fail(f"{what}: the build VM's compiler sees {problem}")


def how_alike(same, total):
    return ("all the same bytes" if same == total else
            f"{same} of {total} the same bytes, the others the same but inside sections")


def compiled_both_ways(command, out, cwd, what):
    """Compiles natively, then emulated, into the same out: True when the
    bytes are the same, False when they differ only inside sections"""
    must(command, cwd, NATIVE_ENV, what)
    os.replace(out, out + ".native")
    must(command, cwd, EMULATED, what)
    if same_file(out, out + ".native"):
        return True
    problem, _ = object_difference(out + ".native", out)
    if problem:
        fail(f"{what}: the build VM's compiler makes another object than the image's: {problem}"
             f" ({out}.native and {out})")
    return False


def both_ways(command, out, cwd, what):
    """Runs command natively, then emulated, into the same out: the same bytes?"""
    must(command, cwd, NATIVE_ENV, what)
    os.replace(out, out + ".native")
    must(command, cwd, EMULATED, what)
    if not same_file(out, out + ".native"):
        fail(f"{what}: the build VM's tools make other bytes than the image's ({out} and {out}.native)")


def resolve(path):
    return os.path.realpath(shutil.which(path) or path)


def early():
    start = time.monotonic()
    # The programs every build step starts are the ones mkosi.build swapped
    wants = {
        "/usr/bin/c++": "/usr/bin/x86_64-linux-gnu-g++-14",
        "/usr/bin/cc": "/usr/bin/x86_64-linux-gnu-gcc-14",
        "/usr/bin/as": "/usr/bin/x86_64-linux-gnu-as",
        "/usr/bin/ld": "/usr/bin/x86_64-linux-gnu-ld.bfd",
        "/usr/bin/strip": "/usr/bin/x86_64-linux-gnu-strip",
    }
    for path, want in wants.items():
        if resolve(path) != want:
            fail(f"{path} is {resolve(path)}, not {want}: the image's build tools changed (mkosi/mkosi.build)")
    for driver, prog, want in (("c++", "cc1plus", f"{LIBEXEC}/cc1plus"), ("cc", "cc1", f"{LIBEXEC}/cc1"),
                               ("c++", "as", "/usr/bin/x86_64-linux-gnu-as"),
                               ("c++", "ld", "/usr/bin/x86_64-linux-gnu-ld.bfd")):
        got = subprocess.run([driver, f"-print-prog-name={prog}"], env=EMULATED, capture_output=True,
                             text=True, check=True).stdout.strip()
        if resolve(got) != want:
            fail(f"{driver} starts {resolve(got)} for {prog}, not {want} (mkosi/mkosi.build)")

    with tempfile.TemporaryDirectory(prefix="zirah-native-") as tmp:
        # Predefined macros (CMake's AUTOMOC writes them into moc_predefs.h)
        for driver, lang in (("cc", "c"), ("c++", "c++")):
            for flags in ([], HARD):
                cmd = [driver, f"-x{lang}", *flags, "-dM", "-E", "/dev/null"]
                native = subprocess.run(cmd, env=NATIVE_ENV, capture_output=True, text=True, check=True).stdout
                emulated = subprocess.run(cmd, env=EMULATED, capture_output=True, text=True, check=True).stdout
                if native != emulated:
                    n, e = set(native.splitlines()), set(emulated.splitlines())
                    fail(f"{' '.join(cmd)}: other macros natively: only natively {sorted(n - e)[:10]},"
                         f" only emulated {sorted(e - n)[:10]}")
        # The same #include <...> folders, in the same order
        for driver, lang in (("cc", "c"), ("c++", "c++")):
            cmd = [driver, f"-x{lang}", "-E", "-v", "/dev/null"]
            chains = []
            for env in (NATIVE_ENV, EMULATED):
                err = subprocess.run(cmd, env=dict(env, LC_ALL="C"), capture_output=True, text=True,
                                     check=True).stderr
                m = re.search(r"^#include <\.\.\.> search starts here:\n(.*?)^End of search list\.$", err,
                              re.S | re.M)
                if not m:
                    fail(f"{' '.join(cmd)}: no #include folders in what it says:\n{err[-2000:]}")
                chains.append(m.group(1).split())
            if chains[0] != chains[1]:
                fail(f"{' '.join(cmd)}: other #include folders natively: {chains[0]}, emulated {chains[1]}")
        for name, text in (("t.c", C_TEST), ("t.cpp", CXX_TEST)):
            with open(os.path.join(tmp, name), "w") as f:
                f.write(text)
        flags = " ".join(HARD)
        identical = 0
        for cmd, out, what in ((f"cc {flags} -c t.c -o t.c.o", "t.c.o", "compiling a C test"),
                               (f"c++ {flags} -std=gnu++17 -c t.cpp -o t.cpp.o", "t.cpp.o", "compiling a C++ test")):
            same_source(cmd, tmp, tmp, what)
            identical += compiled_both_ways(cmd, f"{tmp}/{out}", tmp, what)
        both_ways("c++ -O2 -g -Wl,-z,relro -Wl,-z,now t.cpp.o -o t", f"{tmp}/t", tmp, "linking a C++ test")
        both_ways("cp t s && strip s", f"{tmp}/s", tmp, "stripping a C++ test")
        # ...and the VM's own tools did run natively
        trace = f"{tmp}/trace"
        env = dict(NATIVE_ENV, ZIRAH_NATIVE_TRACE=trace)
        must(f"c++ {flags} -c t.cpp -o u.o && cc {flags} -c t.c -o v.o && c++ u.o -o u && strip u", tmp, env,
             "the traced build")
        with open(trace) as f:
            ran = set(f.read().split())
        missing = {"cc1", "cc1plus", "x86_64-linux-gnu-as", "x86_64-linux-gnu-ld.bfd", "x86_64-linux-gnu-strip"} - ran
        if missing:
            fail(f"the build VM's own {', '.join(sorted(missing))} didn't run")
    print(f"Native tools: a C and a C++ test pass both ways: macros, #include folders, preprocessed text, objects"
          f" ({how_alike(identical, 2)}), link and strip the same bytes ({time.monotonic() - start:.0f} s)")


def compile_entries(build):
    """Every C and C++ compile of the build and of its ExternalProjects'
    own builds (llama.cpp, whisper.cpp): (directory, command, object,
    depfile, ninja folder)"""
    dirs = [build]
    for top, subdirs, files in os.walk(build):
        if top != build and "build.ninja" in files:
            dirs.append(top)
            subdirs[:] = []
        else:
            subdirs[:] = [d for d in subdirs if d not in ("CMakeFiles", ".rcc", ".qt") and not d.endswith("_autogen")]
    entries = []
    for d in dirs:
        db = subprocess.run(["ninja", "-C", d, "-t", "compdb", "-x"], capture_output=True, text=True, check=True)
        for e in json.loads(db.stdout):
            cmd = e["command"]
            first = cmd.split(None, 1)[:1]
            if [os.path.basename(f) for f in first] not in (["c++"], ["cc"], ["g++"], ["gcc"]) \
                    or not re.search(r"\s-c\s", cmd):
                continue
            out = re.search(r"\s-o\s+(\S+)", cmd)
            dep = re.search(r"\s-MF\s+(\S+)", cmd)
            if not out:
                continue
            obj = os.path.normpath(os.path.join(e["directory"], out.group(1)))
            if os.path.isfile(obj):
                entries.append((e["directory"], cmd, obj,
                                os.path.normpath(os.path.join(e["directory"], dep.group(1))) if dep else None, d))
    return entries


def link_targets(d):
    """The programs and libraries linked in ninja folder d: (output, command)"""
    out = subprocess.run(["ninja", "-C", d, "-t", "targets", "all"], capture_output=True, text=True, check=True)
    found = []
    for line in out.stdout.splitlines():
        target, _, rule = line.rpartition(": ")
        if re.match(r"(CXX|C)_(EXECUTABLE|SHARED_LIBRARY|MODULE_LIBRARY)_LINKER__", rule):
            path = os.path.join(d, target)
            if os.path.isfile(path) and not os.path.islink(path):
                found.append(target)
    return found


def link_command(d, target):
    """The link step itself of target: its command without CMake's ':' and
    POST_BUILD parts"""
    out = subprocess.run(["ninja", "-C", d, "-t", "commands", "-s", target], capture_output=True, text=True,
                         check=True).stdout.strip().splitlines()
    if not out:
        return None
    parts = [p for p in out[-1].split(" && ") if re.search(r"\s-o\s+" + re.escape(target) + r"(\s|$)", p)]
    return parts[0] if len(parts) == 1 else None


def with_output(command, flag, path):
    """command with the file after flag (-o, -MF) replaced by path"""
    return re.sub(r"(\s" + flag + r"\s+)\S+", lambda m: m.group(1) + path, command, count=1)


def link_to(command, out):
    """A link command writing its program to out, and the dependency list
    the linker writes for ninja (CMake's -Wl,--dependency-file=) beside it"""
    command = with_output(command, "-o", out)
    return re.sub(r"(-Wl,--dependency-file=)\S+", lambda m: m.group(1) + out + ".d", command)


def pick(items, fractions):
    """Spread over items sorted by size: the ones at these fractions"""
    if not items:
        return []
    items = sorted(items, key=lambda e: (os.path.getsize(e[2]), e[2]))
    return list(dict.fromkeys(items[min(len(items) - 1, int(len(items) * f))] for f in fractions))


def build(build_dir, jobs):
    start = time.monotonic()
    entries = compile_entries(build_dir)
    if not entries:
        fail(f"no compiles found in {build_dir}")
    kinds = {"qml": [], "moc": [], "c": [], "external": [], "own": []}
    for e in entries:
        directory, cmd, obj, dep, ninja_dir = e
        if ninja_dir != build_dir:
            kinds["external"].append(e)
        elif "/.rcc/qmlcache/" in obj:
            kinds["qml"].append(e)
        elif "_autogen/" in obj:
            kinds["moc"].append(e)
        elif os.path.basename(cmd.split(None, 1)[0]) in ("cc", "gcc"):
            kinds["c"].append(e)
        else:
            kinds["own"].append(e)
    sample = (pick(kinds["own"], (0.3, 0.5, 0.7)) + pick(kinds["qml"], (0.4, 0.6)) + pick(kinds["moc"], (0.5,))
              + pick(kinds["c"], (0.5,)) + pick(kinds["external"], (0.5,)))

    with tempfile.TemporaryDirectory(prefix="zirah-native-", dir=build_dir) as tmp:
        def one(i_entry):
            i, (directory, cmd, obj, dep, _) = i_entry
            out = f"{tmp}/{i}/{os.path.basename(obj)}"
            os.makedirs(os.path.dirname(out))
            cmd = with_output(cmd, "-o", out)
            if dep:
                cmd = with_output(cmd, "-MF", f"{tmp}/{i}/dep.d")
            what = f"compiling {os.path.relpath(obj, build_dir)}"
            same_source(cmd, directory, f"{tmp}/{i}", what)
            return compiled_both_ways(cmd, out, directory, what), same_file(out + ".native", obj)

        with ThreadPoolExecutor(max_workers=max(1, min(jobs, 4))) as pool:
            as_built = list(pool.map(one, enumerate(sample)))

        # One program: the smallest of over 100 KB, linked both ways, then stripped both ways
        programs = [t for t in link_targets(build_dir)
                    if os.path.getsize(os.path.join(build_dir, t)) > 100_000 and not t.endswith((".so", ".a"))
                    and ".so." not in t]
        programs.sort(key=lambda t: (os.path.getsize(os.path.join(build_dir, t)), t))
        linked = None
        for target in programs:
            cmd = link_command(build_dir, target)
            if cmd:
                out = f"{tmp}/{os.path.basename(target)}"
                both_ways(link_to(cmd, out), out, build_dir, f"linking {target}")
                both_ways(f"cp {out}.native {out}.s && strip {out}.s", f"{out}.s", tmp, f"stripping {target}")
                linked = (target, same_file(out + ".native", os.path.join(build_dir, target)))
                break
        if not linked:
            fail("found no program to link both ways")
    print(f"Native tools: {len(sample)} of the build's objects pass both ways"
          f" ({how_alike(sum(a for a, _ in as_built), len(sample))}; {sum(b for _, b in as_built)} the same as in the"
          f" build folder), {linked[0]} and its stripped copy the same bytes"
          f" ({'also' if linked[1] else 'not'} as in the build folder; {time.monotonic() - start:.0f} s)")
    if os.environ.get("ZIRAH_NATIVE_VERIFY") == "all":
        verify_all(build_dir, int(os.environ.get("ZIRAH_NATIVE_VERIFY_JOBS") or jobs), entries)


def verify_all(build_dir, jobs, entries):
    """Everything this build left as it was, made again natively in place,
    against what the emulated tools made earlier"""
    started = os.path.getmtime(f"{NATIVE}/started")
    old = [e for e in entries if os.path.getmtime(e[2]) < started]
    print(f"Native tools, ZIRAH_NATIVE_VERIFY=all: {len(old)} of {len(entries)} objects were made before this"
          f" build; making each again natively, {jobs} at once…", flush=True)
    start = time.monotonic()
    differ, inside, kinds, broken, cpu, lock = [], [], collections.Counter(), [], [0.0], threading.Lock()
    kept = os.path.join(build_dir, "zirah-native-differ")
    shutil.rmtree(kept, ignore_errors=True)
    scratch = tempfile.mkdtemp(prefix="zirah-native-verify-", dir=build_dir)

    def again(entry):
        directory, cmd, obj, dep, _ = entry
        aside = obj + ".zirah-verify"
        dep_was = dep is not None and os.path.exists(dep)
        os.replace(obj, aside)
        try:
            t = time.monotonic()
            err = sh(cmd, directory, NATIVE_ENV)
            with lock:
                cpu[0] += time.monotonic() - t
            if err is not None:
                broken.append((obj, err[-500:]))
            elif not same_file(obj, aside):
                copy = os.path.join(kept, os.path.relpath(obj, build_dir))
                os.makedirs(os.path.dirname(copy), exist_ok=True)
                shutil.copy2(obj, copy)
                problem, sections = object_difference(obj, aside)
                if not problem:
                    tmp = tempfile.mkdtemp(dir=scratch)
                    problem = source_difference(cmd, directory, tmp, f"compiling {obj}")
                    os.rmdir(tmp)
                with lock:
                    if problem:
                        differ.append((obj, problem))
                    else:
                        inside.append(obj)
                        kinds.update({kind_of(x) for x in sections})
        finally:
            os.replace(aside, obj)  # the emulated one, as it was (and its time)
            if dep is not None and not dep_was and os.path.exists(dep):
                os.remove(dep)

    with ThreadPoolExecutor(max_workers=jobs) as pool:
        list(pool.map(again, old))
    shutil.rmtree(scratch, ignore_errors=True)
    wall = time.monotonic() - start
    peak = resource.getrusage(resource.RUSAGE_CHILDREN).ru_maxrss / 1024
    print(f"Native tools: of {len(old)} objects, {len(old) - len(differ) - len(inside) - len(broken)} the same"
          f" bytes, {len(inside)} the same but inside sections (same preprocessed text, sections, symbols,"
          f" relocations and notes; contents differ in {', '.join(f'{k} {n}' for k, n in kinds.most_common(8))}),"
          f" {len(differ)} otherwise ({wall / 60:.1f} min, {cpu[0] / 3600:.2f} h of compiling, the biggest"
          f" compile {peak:.0f} MB; native copies of those that differ in {os.path.relpath(kept, build_dir)}/)",
          flush=True)

    # The programs and libraries this build didn't link again
    links = []
    for d in sorted({e[4] for e in entries}):
        for target in link_targets(d):
            path = os.path.join(d, target)
            if os.path.getmtime(path) < started:
                links.append((d, target, path))
    ldiffer = []

    def relink(link):
        d, target, path = link
        cmd = link_command(d, target)
        if not cmd:
            broken.append((path, "no single link command"))
            return
        tmp = path + ".zirah-verify"
        err = sh(link_to(cmd, tmp), d, NATIVE_ENV)
        try:
            if err is not None:
                broken.append((path, err[-500:]))
            elif not same_file(tmp, path):
                ldiffer.append(path)
        finally:
            for f in (tmp, tmp + ".d"):
                if os.path.exists(f):
                    os.remove(f)

    start = time.monotonic()
    with ThreadPoolExecutor(max_workers=jobs) as pool:
        list(pool.map(relink, links))
    print(f"Native tools: {len(links) - len(ldiffer)} of {len(links)} programs and libraries linked again"
          f" the same ({(time.monotonic() - start) / 60:.1f} min)", flush=True)
    for path, problem in differ[:30]:
        print(f"  not the same: {os.path.relpath(path, build_dir)}: {problem}", file=sys.stderr)
    for path in ldiffer[:30]:
        print(f"  not the same: {os.path.relpath(path, build_dir)}", file=sys.stderr)
    for path, err in broken[:10]:
        print(f"  didn't build: {os.path.relpath(path, build_dir)}: {err}", file=sys.stderr)
    if differ or ldiffer or broken:
        fail(f"ZIRAH_NATIVE_VERIFY=all: {len(differ)} objects and {len(ldiffer)} programs differ,"
             f" {len(broken)} didn't build")


if __name__ == "__main__":
    if sys.argv[1:2] == ["early"]:
        early()
    elif sys.argv[1:2] == ["build"] and len(sys.argv) == 4:
        build(os.path.abspath(sys.argv[2]), int(sys.argv[3]))
    else:
        sys.exit("usage: check.py early | build DIR JOBS")
