//! D. How exposed each of Zirah's own services is: systemd-analyze's
//! "security" score (0 = walled in tight, 10 = nothing walled), worked out
//! offline from the unit files, as "system/UNIT SCORE" and "user/UNIT SCORE".
//!
//! systemd-analyze --root wants a whole system, and its user units can't be
//! read under --root at all ("--user" there fails), so the unit folders are
//! copied into two small throwaway roots: one with the system units, one with
//! the user units in the system folders (the score depends only on the
//! unit's settings, so it comes out the same). Each root's /etc/systemd is
//! the image's defaults (usr/share/factory/etc/systemd), whose drop-ins
//! count too.

use crate::baseline::tenths;
use crate::report::Report;
use std::fs;
use std::io;
use std::os::unix::fs::symlink;
use std::path::{Path, PathBuf};
use std::process::{Command, Stdio};

/// A folder that is removed again when this goes away.
struct Scratch(PathBuf);

impl Drop for Scratch {
    fn drop(&mut self) {
        let _ = fs::remove_dir_all(&self.0);
    }
}

pub fn list(usr: &Path, r: &mut Report) -> Option<Vec<String>> {
    let scratch = match make_scratch() {
        Ok(s) => s,
        Err(e) => {
            r.bad(format!("can't make a folder for systemd-analyze: {e}"));
            return None;
        }
    };
    let mut lines = Vec::new();
    let mut failed = false;
    for scope in ["system", "user"] {
        let units = usr.join("lib/systemd").join(scope);
        if !units.is_dir() {
            continue;
        }
        let root = scratch.0.join(scope);
        if let Err(e) = make_root(&root, &units, &usr.join("share/factory/etc/systemd").join(scope), scope == "user") {
            r.bad(format!("can't copy the {scope} units for systemd-analyze: {e}"));
            return None;
        }
        // Zirah's own services, not their aliases (symlinks)
        let mut names = Vec::new();
        for entry in fs::read_dir(&units).into_iter().flatten().flatten() {
            let name = entry.file_name().to_string_lossy().into_owned();
            if entry.file_type().is_ok_and(|t| t.is_file()) && name.starts_with("zirah-") && name.ends_with(".service") {
                names.push(name);
            }
        }
        names.sort();
        for unit in names {
            match score(&root, &unit) {
                Ok(s) => lines.push(format!("{scope}/{unit} {s}")),
                Err(e) => {
                    r.bad(format!("systemd-analyze couldn't score {scope}/{unit}: {e}"));
                    failed = true;
                }
            }
        }
    }
    if failed {
        return None;
    }
    if lines.is_empty() {
        r.bad("no zirah-*.service units in lib/systemd/system or lib/systemd/user");
        return None;
    }
    let worst = lines.iter().max_by_key(|l| tenths(l.rsplit(' ').next().unwrap_or(""))).cloned().unwrap_or_default();
    r.ok(format!("{} of Zirah's own services scored by systemd-analyze (most exposed: {worst})", lines.len()));
    Some(lines)
}

fn make_scratch() -> io::Result<Scratch> {
    let base = std::env::temp_dir();
    for n in 0..100 {
        let dir = base.join(format!("zirah-release-audit.{}.{n}", std::process::id()));
        match fs::create_dir(&dir) {
            Ok(()) => return Ok(Scratch(dir)),
            Err(e) if e.kind() == io::ErrorKind::AlreadyExists => continue,
            Err(e) => return Err(e),
        }
    }
    Err(io::Error::new(io::ErrorKind::AlreadyExists, "no free name in the temporary folder"))
}

/// ROOT/usr/lib/systemd/system = the units, ROOT/etc/systemd/system = the
/// /etc defaults; the scope's own folder names link to them, for links
/// inside that point at /usr/lib/systemd/user/….
fn make_root(root: &Path, units: &Path, etc: &Path, user: bool) -> io::Result<()> {
    copy_tree(units, &root.join("usr/lib/systemd/system"))?;
    if etc.is_dir() {
        copy_tree(etc, &root.join("etc/systemd/system"))?;
    } else {
        fs::create_dir_all(root.join("etc/systemd/system"))?;
    }
    if user {
        symlink("system", root.join("usr/lib/systemd/user"))?;
        symlink("system", root.join("etc/systemd/user"))?;
    }
    Ok(())
}

/// A copy, with symlinks kept as symlinks (aliases, .wants, masks).
fn copy_tree(from: &Path, to: &Path) -> io::Result<()> {
    fs::create_dir_all(to)?;
    for entry in fs::read_dir(from)? {
        let entry = entry?;
        let kind = entry.file_type()?;
        let dest = to.join(entry.file_name());
        if kind.is_symlink() {
            symlink(fs::read_link(entry.path())?, &dest)?;
        } else if kind.is_dir() {
            copy_tree(&entry.path(), &dest)?;
        } else if kind.is_file() {
            fs::copy(entry.path(), &dest)?;
        }
    }
    Ok(())
}

/// systemd-analyze's overall score for one unit ("5.9"). A template
/// (zirah-vpn@.service) is scored as an instance of it.
fn score(root: &Path, unit: &str) -> Result<String, String> {
    let out = Command::new("systemd-analyze")
        .args(["security", "--offline=true", "--no-pager"])
        .arg(format!("--root={}", root.display()))
        .arg(unit)
        .env("LC_ALL", "C")
        .env("SYSTEMD_COLORS", "0")
        .env_remove("SYSTEMD_UNIT_PATH")
        .current_dir("/")
        .stdin(Stdio::null())
        .output()
        .map_err(|e| format!("can't run systemd-analyze: {e}"))?;
    let stdout = String::from_utf8_lossy(&out.stdout);
    for line in stdout.lines() {
        // "-> Overall exposure level for zirah-aid.service: 5.9 MEDIUM :-|"
        if let Some(at) = line.find("Overall exposure level for ") {
            let value = line[at..].split(": ").nth(1).and_then(|v| v.split_whitespace().next());
            if let Some(v) = value.filter(|v| v.parse::<f64>().is_ok()) {
                return Ok(v.to_string());
            }
        }
    }
    let stderr = String::from_utf8_lossy(&out.stderr);
    Err(stderr.lines().last().unwrap_or("no score in its output").to_string())
}
