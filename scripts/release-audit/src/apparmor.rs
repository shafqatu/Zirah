//! C. The AppArmor profiles the image loads at start and their modes, as
//! "name mode" lines. A sealed Zirah's /etc is its defaults in
//! /usr/share/factory/etc with the person's changes on top (an overlay made
//! in the initrd, sysroot-etc.mount), so the profiles that ship are in
//! usr/share/factory/etc/apparmor.d; --apparmor-dir points elsewhere.
//!
//! The mode is "enforce" unless the profile's flags say complain, kill,
//! prompt or unconfined; a file named in disable/ isn't loaded ("disabled"),
//! one in force-complain/ is loaded in complain mode. Child profiles and hats
//! are listed as parent//child, with their own flags.

use crate::report::Report;
use std::fs;
use std::path::{Path, PathBuf};

const IN_USR: &str = "share/factory/etc/apparmor.d";

pub fn list(usr: &Path, dir: Option<&Path>, r: &mut Report) -> Option<Vec<String>> {
    let dir: PathBuf = match dir {
        Some(d) => d.to_path_buf(),
        None => usr.join(IN_USR),
    };
    let mut names: Vec<String> = match fs::read_dir(&dir) {
        Ok(entries) => entries.filter_map(|e| e.ok()).map(|e| e.file_name().to_string_lossy().into_owned()).collect(),
        Err(e) => {
            r.bad(format!(
                "no AppArmor profiles in {} ({e}); if this image keeps them elsewhere, pass --apparmor-dir",
                dir.display()
            ));
            return None;
        }
    };
    names.sort();
    let mut lines = Vec::new();
    let mut unreadable = Vec::new();
    for name in names {
        let path = dir.join(&name);
        // apparmor_parser's own list of names it passes over
        if !path.is_file() || skipped(&name) {
            continue;
        }
        let Ok(text) = fs::read_to_string(&path) else {
            unreadable.push(name);
            continue;
        };
        let disabled = dir.join("disable").join(&name).exists();
        let forced = dir.join("force-complain").join(&name).exists();
        for (profile, mode) in profiles(&text) {
            let mode = if disabled {
                "disabled"
            } else if forced && mode == "enforce" {
                "complain"
            } else {
                mode
            };
            lines.push(format!("{profile} {mode}"));
        }
    }
    if !unreadable.is_empty() {
        r.bad(format!("AppArmor files that can't be read: {}", unreadable.join(", ")));
    }
    lines.sort();
    lines.dedup();
    if lines.is_empty() {
        r.bad(format!("no AppArmor profiles found in {}", dir.display()));
        return None;
    }
    let count = |m: &str| lines.iter().filter(|l| l.ends_with(&format!(" {m}"))).count();
    r.ok(format!(
        "{} AppArmor profiles in {}: {} enforce, {} complain, {} unconfined, {} other",
        lines.len(),
        if dir.starts_with(usr) { format!("/usr/{IN_USR}") } else { dir.display().to_string() },
        count("enforce"),
        count("complain"),
        count("unconfined"),
        lines.len() - count("enforce") - count("complain") - count("unconfined"),
    ));
    Some(lines)
}

fn skipped(name: &str) -> bool {
    const ENDINGS: [&str; 13] = [
        "~", ".dpkg-new", ".dpkg-old", ".dpkg-dist", ".dpkg-bak", ".dpkg-remove", ".pacsave", ".pacnew", ".rpmnew",
        ".rpmsave", ".orig", ".rej", ".swp",
    ];
    name.starts_with('.') || name == "README" || ENDINGS.iter().any(|e| name.ends_with(e))
}

/// The profiles in one file: (name, mode). Line by line: a profile starts on
/// a line ending in "{" and ends on a line starting with "}". Braces inside
/// a line (globs like /usr/{bin,sbin}/foo, variables like @{HOME}) don't
/// open or close anything.
fn profiles(text: &str) -> Vec<(String, &'static str)> {
    let mut found = Vec::new();
    // for each open block, the profile it is (None: some other block)
    let mut open: Vec<Option<String>> = Vec::new();
    for raw in text.lines() {
        let line = strip_comment(raw).trim();
        if let Some(head) = line.strip_suffix('{') {
            let parent = open.iter().rev().flatten().next().cloned();
            let block = header(head.trim(), parent.is_some()).map(|(name, mode)| {
                let full = match &parent {
                    Some(p) => format!("{p}//{name}"),
                    None => name,
                };
                found.push((full.clone(), mode));
                full
            });
            open.push(block);
        } else if line.starts_with('}') {
            open.pop();
        }
    }
    found
}

/// "#" starts a comment, except in "#include" (the old spelling of include).
fn strip_comment(line: &str) -> &str {
    let t = line.trim_start();
    if t.starts_with("#include") {
        return t;
    }
    match line.find('#') {
        Some(at) => &line[..at],
        None => line,
    }
}

/// A profile's name and mode from the text before its "{", or None when the
/// block isn't a profile. At the top: "profile NAME …", or a path or
/// variable naming the program ("/usr/sbin/cupsd flags=(…)"); inside one:
/// "profile NAME", "hat NAME" or "^NAME".
fn header(head: &str, nested: bool) -> Option<(String, &'static str)> {
    let rest = if let Some(rest) = head.strip_prefix("profile ") {
        rest.trim_start()
    } else if let Some(rest) = head.strip_prefix("hat ") {
        rest.trim_start()
    } else if let Some(rest) = head.strip_prefix('^') {
        rest
    } else if !nested && (head.starts_with('/') || head.starts_with("@{") || head.starts_with('"')) {
        head
    } else {
        return None;
    };
    let name = if let Some(quoted) = rest.strip_prefix('"') {
        quoted.split('"').next().unwrap_or("").to_string()
    } else {
        rest.split_whitespace().next().unwrap_or("").to_string()
    };
    if name.is_empty() {
        return None;
    }
    Some((name, mode(rest)))
}

/// The mode from a profile's flags: "flags=(complain,attach_disconnected)",
/// or a bare "(…)" at the end of the header.
fn mode(head: &str) -> &'static str {
    let flags = match (head.rfind('('), head.rfind(')')) {
        (Some(a), Some(b)) if a < b && head[b + 1..].trim().is_empty() => &head[a + 1..b],
        _ => "",
    };
    let words: Vec<&str> = flags.split(|c: char| c == ',' || c.is_whitespace()).filter(|w| !w.is_empty()).collect();
    for m in ["unconfined", "complain", "kill", "prompt", "default_allow"] {
        if words.contains(&m) {
            return m;
        }
    }
    "enforce"
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn reads_profiles() {
        let text = "abi <abi/4.0>,\n#include <tunables/global>\n\
            profile zirah-qemu /usr/bin/qemu-system-{aarch64,x86_64} flags=(attach_disconnected) {\n\
              /usr/{bin,sbin}/foo rix,  # a { in a comment {\n\
              owner @{HOME}/** r,\n\
              profile command flags=(complain) {\n  /bin/sh ix,\n  }\n\
              ^hat {\n  }\n\
            }\n\
            /usr/sbin/cupsd flags=(complain, attach_disconnected mediate_deleted) {\n}\n\
            profile 1password /opt/1Password/1password flags=(unconfined) {\n}\n";
        assert_eq!(
            profiles(text),
            vec![
                ("zirah-qemu".to_string(), "enforce"),
                ("zirah-qemu//command".to_string(), "complain"),
                ("zirah-qemu//hat".to_string(), "enforce"),
                ("/usr/sbin/cupsd".to_string(), "complain"),
                ("1password".to_string(), "unconfined"),
            ]
        );
    }
}
