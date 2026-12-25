//! A. How Zirah's own programs and libraries were built. The list is
//! usr/share/zirah/own-files.txt, which the image build writes from cmake's
//! install manifest (mkosi/mkosi.build.chroot, new in 0.9.8). Debian's own
//! programs and the pinned outside builds aren't Zirah's to fix, so only
//! Zirah's are held to this.

use crate::elf::{self, Elf, Opened};
use crate::report::{few, Report};
use crate::walk::{shown, walk};
use std::fs;
use std::path::{Path, PathBuf};

const OWN_FILES: &str = "share/zirah/own-files.txt";

/// One check that fails the release: its words and the files that fail it.
struct Fault {
    what: &'static str,
    files: Vec<String>,
}

pub fn check(usr: &Path, fallback: bool, r: &mut Report) {
    let Some(files) = own_files(usr, fallback, r) else { return };
    let mut faults = [
        "executables that aren't PIE (ET_EXEC)",
        "with no PT_GNU_RELRO",
        "without BIND_NOW (lazy binding: RELRO only partial)",
        "with text relocations (DT_TEXTREL)",
        "with a segment both writable and executable",
        "with an executable stack (PT_GNU_STACK with X)",
        "with no PT_GNU_STACK (the stack may be executable)",
        "with an RPATH/RUNPATH outside /usr and $ORIGIN",
        "that can't be read",
    ]
    .map(|what| Fault { what, files: Vec::new() });
    let (mut programs, mut libraries, mut other_elf) = (0, 0, Vec::new());
    // Only counted: (have the symbols, without stack protector, without
    // fortified calls) and the chip's marks per architecture
    let (mut with_symbols, mut no_ssp, mut no_fortify) = (0, Vec::new(), Vec::new());
    let mut marks: Vec<(u16, u32, String)> = Vec::new();
    // Go programs (the friend line, rclone): memory-safe code that Go's own
    // linker lays out, static and without the C compiler's flags. They're
    // named, not failed; the other checks (W+X, stack, text relocations,
    // search paths) still hold them.
    let mut go = Vec::new();

    for path in &files {
        let name = shown(path.strip_prefix(usr).unwrap_or(path));
        let is_go = is_go_program(path);
        let elf = match Elf::open(path) {
            Ok(Opened::Elf(e)) => e,
            Ok(Opened::NotElf) => continue,
            Ok(Opened::OtherElf) => {
                other_elf.push(name);
                continue;
            }
            Err(e) => {
                faults[8].files.push(format!("{name} ({e})"));
                continue;
            }
        };
        if elf.kind != elf::ET_EXEC && elf.kind != elf::ET_DYN {
            other_elf.push(name);
            continue;
        }
        let dynamic = match elf.dynamic() {
            Ok(d) => d,
            Err(e) => {
                faults[8].files.push(format!("{name} ({e})"));
                continue;
            }
        };
        let tag = |t: i64| dynamic.iter().find(|(k, _)| *k == t).map(|(_, v)| *v);
        let flags = tag(elf::DT_FLAGS).unwrap_or(0);
        let flags_1 = tag(elf::DT_FLAGS_1).unwrap_or(0);
        // A PIE program has an interpreter (or says it's PIE, if static); a
        // shared library has neither
        if elf.kind == elf::ET_EXEC || elf.has(elf::PT_INTERP) || flags_1 & elf::DF_1_PIE != 0 {
            programs += 1;
        } else {
            libraries += 1;
        }

        if is_go {
            go.push(name.clone());
        } else {
            if elf.kind == elf::ET_EXEC {
                faults[0].files.push(name.clone());
            }
            if !elf.has(elf::PT_GNU_RELRO) {
                faults[1].files.push(name.clone());
            }
            let now = tag(elf::DT_BIND_NOW).is_some() || flags & elf::DF_BIND_NOW != 0 || flags_1 & elf::DF_1_NOW != 0;
            if !dynamic.is_empty() && !now {
                faults[2].files.push(name.clone());
            }
        }
        if tag(elf::DT_TEXTREL).is_some() || flags & elf::DF_TEXTREL != 0 {
            faults[3].files.push(name.clone());
        }
        let wx = elf::PF_W | elf::PF_X;
        if elf.segments.iter().any(|s| s.kind == elf::PT_LOAD && s.flags & wx == wx) {
            faults[4].files.push(name.clone());
        }
        match elf.segment(elf::PT_GNU_STACK) {
            Some(s) if s.flags & elf::PF_X != 0 => faults[5].files.push(name.clone()),
            Some(_) => {}
            None => faults[6].files.push(name.clone()),
        }
        let paths: Vec<_> = dynamic.iter().filter(|(t, _)| *t == elf::DT_RPATH || *t == elf::DT_RUNPATH).collect();
        if !paths.is_empty() {
            match elf.dynamic_strings(&dynamic) {
                Ok(strings) => {
                    for (t, at) in paths {
                        let value = elf::string_at(&strings, *at);
                        if !value.split(':').all(search_path_ok) {
                            let kind = if *t == elf::DT_RPATH { "RPATH" } else { "RUNPATH" };
                            faults[7].files.push(format!("{name} ({kind} {value})"));
                        }
                    }
                }
                Err(e) => faults[8].files.push(format!("{name} ({e})")),
            }
        }

        match elf.dynamic_symbols() {
            Ok(Some(symbols)) => {
                with_symbols += 1;
                if !symbols.iter().any(|s| s == "__stack_chk_fail" || s == "__stack_chk_guard") {
                    no_ssp.push(name.clone());
                }
                if !symbols.iter().any(|s| s.starts_with("__") && s.ends_with("_chk")) {
                    no_fortify.push(name.clone());
                }
            }
            Ok(None) => {}
            Err(e) => faults[8].files.push(format!("{name} ({e})")),
        }
        match elf.feature_bits() {
            Ok(bits) => marks.push((elf.machine, bits, name)),
            Err(e) => faults[8].files.push(format!("{name} ({e})")),
        }
    }

    let total = programs + libraries;
    if total == 0 {
        r.bad("no ELF programs or libraries of Zirah's own to check");
        return;
    }
    r.ok(format!("{total} of Zirah's own ELF files to check: {programs} programs, {libraries} libraries"));
    for f in &faults {
        if f.files.is_empty() {
            continue;
        }
        let msg = format!("{} of {total} {}: {}", f.files.len(), f.what, r.some(&f.files));
        r.bad(msg);
    }
    if faults.iter().all(|f| f.files.is_empty()) {
        r.ok("all PIE, full RELRO (BIND_NOW), no text relocations, no writable and executable segment, no executable stack, RPATH/RUNPATH only in /usr or $ORIGIN");
    }
    if !go.is_empty() {
        r.note(format!("{} Go programs, held to the checks that apply to Go's own linker (not PIE/RELRO/BIND_NOW): {}", go.len(), few(&go, 4)));
    }
    if !other_elf.is_empty() {
        r.note(format!("{} ELF files not checked (not a 64-bit little-endian program or library): {}", other_elf.len(), few(&other_elf, 4)));
    }

    // Only told: these depend on the code (a program with no arrays on its
    // stack has nothing to protect) or on every object linked having them
    if no_ssp.is_empty() {
        r.note(format!("stack protector: all {with_symbols} with dynamic symbols use it"));
    } else {
        r.note(format!("stack protector: {} of {with_symbols} with dynamic symbols use none (no __stack_chk_fail/__stack_chk_guard): {}", no_ssp.len(), few(&no_ssp, 4)));
    }
    if no_fortify.is_empty() {
        r.note(format!("fortified calls: all {with_symbols} call some *_chk function"));
    } else {
        r.note(format!("fortified calls: {} of {with_symbols} call no *_chk function: {}", no_fortify.len(), few(&no_fortify, 4)));
    }
    for (machine, names) in [(elf::EM_AARCH64, ["BTI", "PAC"]), (elf::EM_X86_64, ["IBT", "SHSTK"])] {
        let these: Vec<_> = marks.iter().filter(|(m, _, _)| *m == machine).collect();
        if these.is_empty() {
            continue;
        }
        let mut parts = Vec::new();
        for (bit, mark) in names.iter().enumerate() {
            let without: Vec<String> = these.iter().filter(|(_, b, _)| b & (1 << bit) == 0).map(|(_, _, n)| n.clone()).collect();
            let with = these.len() - without.len();
            let mut part = format!("{mark} {with} of {}", these.len());
            if !without.is_empty() && with > 0 {
                part += &format!(" (not: {})", few(&without, 3));
            }
            parts.push(part);
        }
        r.note(format!("{} marks in the GNU property note: {}", if machine == elf::EM_AARCH64 { "aarch64" } else { "x86-64" }, parts.join("; ")));
    }
}

/// A Go program: its build information starts with this mark (in
/// .go.buildinfo, which every Go program since 1.13 has)
fn is_go_program(path: &Path) -> bool {
    const MARK: &[u8] = b"\xff Go buildinf:";
    match fs::read(path) {
        Ok(bytes) => bytes.windows(MARK.len()).any(|w| w == MARK),
        Err(_) => false,
    }
}

/// A search path a program may load libraries from: one in /usr (read-only,
/// verified), or one beside the program ($ORIGIN, itself in /usr).
fn search_path_ok(entry: &str) -> bool {
    for origin in ["$ORIGIN", "${ORIGIN}"] {
        if let Some(rest) = entry.strip_prefix(origin) {
            return rest.is_empty() || rest.starts_with('/');
        }
    }
    (entry == "/usr" || entry.starts_with("/usr/")) && !entry.split('/').any(|part| part == "..")
}

/// The files to check: own-files.txt's ELF files, or with --fallback (for
/// images before 0.9.8) those whose path has "zirah" in it.
fn own_files(usr: &Path, fallback: bool, r: &mut Report) -> Option<Vec<PathBuf>> {
    let list = usr.join(OWN_FILES);
    match fs::read_to_string(&list) {
        Ok(text) => {
            let (mut files, mut missing, mut elsewhere, mut listed) = (Vec::new(), Vec::new(), Vec::new(), 0);
            for line in text.lines().map(str::trim).filter(|l| !l.is_empty() && !l.starts_with('#')) {
                listed += 1;
                // /usr/… is in the tree; /etc/… is in its copy under /usr
                let path = if let Some(rest) = line.strip_prefix("/usr/") {
                    usr.join(rest)
                } else if let Some(rest) = line.strip_prefix("/etc/") {
                    usr.join("share/factory/etc").join(rest)
                } else {
                    elsewhere.push(line.to_string());
                    continue;
                };
                match fs::symlink_metadata(&path) {
                    // a link's target is listed too (libzirah.so → libzirah.so.1)
                    Ok(m) if m.file_type().is_symlink() => {}
                    Ok(m) if m.is_file() => {
                        if elf::is_elf(&path) {
                            files.push(path);
                        }
                    }
                    Ok(_) => {}
                    Err(_) => missing.push(line.to_string()),
                }
            }
            r.ok(format!("/usr/{OWN_FILES} lists {listed} files of Zirah's own"));
            if !missing.is_empty() {
                r.note(format!("{} listed files aren't in this /usr: {}", missing.len(), few(&missing, 4)));
            }
            if !elsewhere.is_empty() {
                r.note(format!("{} listed files are outside /usr and /etc, not checked: {}", elsewhere.len(), few(&elsewhere, 4)));
            }
            Some(files)
        }
        Err(_) if !fallback => {
            r.bad(format!("no /usr/{OWN_FILES} (mkosi.build.chroot writes it from cmake's install manifest): can't tell which programs are Zirah's own"));
            None
        }
        Err(_) => {
            let mut files = Vec::new();
            let found = walk(usr, &mut |rel, meta| {
                if meta.is_file() && rel.to_string_lossy().to_lowercase().contains("zirah") && elf::is_elf(&usr.join(rel)) {
                    files.push(usr.join(rel));
                }
            });
            if let Err(e) = found {
                r.bad(format!("couldn't look through {}: {e}", usr.display()));
                return None;
            }
            r.note(format!(
                "FALLBACK: no /usr/{OWN_FILES} (an image before 0.9.8), so checking the {} ELF files whose path has \"zirah\" in it; that takes in outside builds kept in Zirah's folders too (Wine, llama.cpp…)",
                files.len()
            ));
            Some(files)
        }
    }
}
