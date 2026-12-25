//! release-audit: Zirah's release-time security audit of a mounted /usr
//! (the image's read-only /usr partition). scripts/release-check.sh runs it,
//! as root in the build VM, on every release build.
//!
//!   A. Zirah's own programs and libraries (usr/share/zirah/own-files.txt) are
//!      hardened: PIE, full RELRO, no text relocations, no writable and
//!      executable segment, no executable stack, RPATH/RUNPATH only in /usr or
//!      $ORIGIN. Stack protector, fortified calls and the chip's branch
//!      protection marks are only counted.
//!   B. Programs with raised rights: setuid/setgid files and file capabilities.
//!   C. AppArmor profiles and their modes.
//!   D. systemd-analyze's exposure score of each of Zirah's own services.
//!   E. B, C and D against the last release's lists (scripts/release-baseline/
//!      ARCH): a line that's new fails, a score worse by more than 0.1 fails,
//!      lines that went away are only told.
//!   F. The same for a list of listening sockets taken in a running test
//!      machine (scripts/release-ports.sh).
//!
//! It prints "  ok: …" and "  RELEASE CHECK FAILED: …" lines as
//! release-check.sh does, and exits 0 only when nothing failed.

mod apparmor;
mod baseline;
mod elf;
mod exposure;
mod hardening;
mod report;
mod rights;
mod walk;

use report::Report;
use std::path::{Path, PathBuf};
use std::process::ExitCode;

const USAGE: &str = "\
Usage:
  release-audit check USR (--baseline DIR | --write-baseline DIR)
                          [--apparmor-dir DIR] [--fallback] [--list-all]
      All of it: A (hardening), and B, C, D compared with DIR's setid.txt,
      apparmor.txt and exposure.txt (or written there for a person to review
      and commit).
  release-audit hardening USR [--fallback] [--list-all]
      Only A.
  release-audit ports FILE (--baseline DIR | --write-baseline DIR)
      A ports list from scripts/release-ports.sh compared with DIR/ports.txt.

  USR             the mounted /usr tree (the image's /usr partition)
  --apparmor-dir  where the profiles are, if not in USR/share/factory/etc/apparmor.d
  --fallback      for images before 0.9.8, which have no own-files.txt: check
                  the ELF files whose path has \"zirah\" in it instead
  --list-all      name every file a hardening check fails, not only the first few
";

/// What the command line asked for.
struct Args {
    command: String,
    target: PathBuf,
    baseline: Option<PathBuf>,
    write_baseline: Option<PathBuf>,
    apparmor_dir: Option<PathBuf>,
    fallback: bool,
    list_all: bool,
}

fn parse_args() -> Result<Args, String> {
    let mut words = std::env::args().skip(1);
    let command = words.next().ok_or("no command")?;
    if !matches!(command.as_str(), "check" | "hardening" | "ports") {
        return Err(format!("unknown command {command}"));
    }
    let mut args = Args {
        command,
        target: PathBuf::new(),
        baseline: None,
        write_baseline: None,
        apparmor_dir: None,
        fallback: false,
        list_all: false,
    };
    let mut target = None;
    while let Some(w) = words.next() {
        let mut value = || words.next().map(PathBuf::from).ok_or(format!("{w} needs a folder"));
        match w.as_str() {
            "--baseline" => args.baseline = Some(value()?),
            "--write-baseline" => args.write_baseline = Some(value()?),
            "--apparmor-dir" => args.apparmor_dir = Some(value()?),
            "--fallback" => args.fallback = true,
            "--list-all" => args.list_all = true,
            _ if w.starts_with("--") => return Err(format!("unknown option {w}")),
            _ if target.is_none() => target = Some(PathBuf::from(&w)),
            _ => return Err(format!("one {} only", if args.command == "ports" { "FILE" } else { "USR" })),
        }
    }
    args.target = target.ok_or("no USR or FILE given")?;
    if args.command != "hardening" && (args.baseline.is_some() == args.write_baseline.is_some()) {
        return Err("give --baseline DIR or --write-baseline DIR (one of them)".into());
    }
    Ok(args)
}

fn main() -> ExitCode {
    let args = match parse_args() {
        Ok(a) => a,
        Err(e) => {
            eprintln!("release-audit: {e}\n\n{USAGE}");
            return ExitCode::from(2);
        }
    };
    let mut r = Report::new(args.list_all);
    if args.command == "ports" {
        ports(&args, &mut r);
    } else {
        let usr = &args.target;
        if !usr.join("lib").is_dir() || !usr.join("bin").is_dir() {
            eprintln!("release-audit: {} doesn't look like a mounted /usr (no lib/ or bin/)", usr.display());
            return ExitCode::from(2);
        }
        println!("Release audit of {} ({}):", usr.display(), baseline::release_name(usr));
        hardening::check(usr, args.fallback, &mut r);
        if args.command == "check" {
            lists(usr, &args, &mut r);
        }
    }
    if r.failed {
        eprintln!("Release audit FAILED.");
        ExitCode::from(1)
    } else {
        println!("Release audit passed.");
        ExitCode::SUCCESS
    }
}

/// B, C and D: made from the tree, then compared with the baseline or written.
fn lists(usr: &Path, args: &Args, r: &mut Report) {
    let from = baseline::release_name(usr);
    let setid = rights::list(usr, r);
    let profiles = apparmor::list(usr, args.apparmor_dir.as_deref(), r);
    let scores = exposure::list(usr, r);
    if let Some(dir) = &args.write_baseline {
        for (name, list) in [("setid", &setid), ("apparmor", &profiles), ("exposure", &scores)] {
            match list {
                Some(lines) => baseline::write(dir, name, &from, lines, r),
                None => r.bad(format!("{name}.txt not written: its list couldn't be made (above)")),
            }
        }
        return;
    }
    let dir = args.baseline.as_deref().expect("checked in parse_args");
    if let Some(lines) = &setid {
        baseline::compare_lines(dir, "setid", "programs with raised rights", lines, r);
    }
    if let Some(lines) = &profiles {
        baseline::compare_lines(dir, "apparmor", "AppArmor profiles", lines, r);
    }
    if let Some(lines) = &scores {
        baseline::compare_scores(dir, "exposure", lines, r);
    }
}

/// F: a list from scripts/release-ports.sh, taken in a running test machine.
fn ports(args: &Args, r: &mut Report) {
    println!("Release audit of the listening sockets in {}:", args.target.display());
    let lines = match baseline::read_list(&args.target) {
        Ok(lines) => lines,
        Err(e) => {
            r.bad(format!("can't read {}: {e}", args.target.display()));
            return;
        }
    };
    if lines.is_empty() {
        r.bad(format!("{} is empty: was scripts/release-ports.sh run as root?", args.target.display()));
        return;
    }
    if let Some(dir) = &args.write_baseline {
        baseline::write(dir, "ports", "a running test machine", &lines, r);
    } else if let Some(dir) = &args.baseline {
        baseline::compare_lines(dir, "ports", "listening sockets", &lines, r);
    }
}
