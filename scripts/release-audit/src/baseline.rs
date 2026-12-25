//! E. The lists against the last release's, kept in scripts/release-baseline/
//! ARCH/NAME.txt: a line that's new fails, a score more than 0.1 worse
//! fails, a line that went away is only told. --write-baseline writes the
//! lists there instead, for a person to read through and commit.

use crate::report::{few, Report};
use std::collections::{BTreeMap, BTreeSet};
use std::fs;
use std::io;
use std::path::Path;

/// "Zirah 0.9.7", from the tree's os-release
pub fn release_name(usr: &Path) -> String {
    let text = fs::read_to_string(usr.join("lib/os-release")).unwrap_or_default();
    text.lines()
        .find_map(|l| l.strip_prefix("PRETTY_NAME="))
        .map(|v| v.trim_matches('"').to_string())
        .unwrap_or_else(|| "a release with no os-release".to_string())
}

/// A list file's lines: spaces evened out, no blank lines or # comments,
/// sorted, each once.
pub fn read_list(path: &Path) -> io::Result<Vec<String>> {
    let text = fs::read_to_string(path)?;
    let set: BTreeSet<String> = text
        .lines()
        .map(|l| l.split_whitespace().collect::<Vec<_>>().join(" "))
        .filter(|l| !l.is_empty() && !l.starts_with('#'))
        .collect();
    Ok(set.into_iter().collect())
}

fn about(name: &str) -> &'static str {
    match name {
        "setid" => "Programs with raised rights in /usr: setuid/setgid files (mode owner group path)\n# and files with capabilities (caps owner group path).",
        "apparmor" => "AppArmor profiles the image loads at start, and their modes (name mode).",
        "exposure" => "systemd-analyze security --offline scores of Zirah's own services (unit score,\n# 0 = walled in tight, 10 = not at all).",
        "ports" => "Listening sockets of a running test machine (proto address:port program), from\n# scripts/release-ports.sh.",
        _ => "",
    }
}

pub fn write(dir: &Path, name: &str, from: &str, lines: &[String], r: &mut Report) {
    let path = dir.join(format!("{name}.txt"));
    let rule = if name == "exposure" {
        "A unit that isn't here, or one scoring more than 0.1 worse, fails the release check."
    } else {
        "A line that isn't here fails the release check."
    };
    let text = format!(
        "# {}\n# From {from}, by release-audit --write-baseline: read it through before committing.\n# {rule}\n{}\n",
        about(name),
        lines.join("\n")
    );
    match fs::create_dir_all(dir).and_then(|_| fs::write(&path, text)) {
        Ok(()) => r.ok(format!("wrote {} ({} lines)", path.display(), lines.len())),
        Err(e) => r.bad(format!("can't write {}: {e}", path.display())),
    }
}

fn load(dir: &Path, name: &str, r: &mut Report) -> Option<Vec<String>> {
    let path = dir.join(format!("{name}.txt"));
    match read_list(&path) {
        Ok(lines) => Some(lines),
        Err(e) => {
            r.bad(format!(
                "no baseline {} ({e}): write one from the last release with --write-baseline, read it through and commit it",
                path.display()
            ));
            None
        }
    }
}

/// Lines that must not grow: setuid/setgid programs, AppArmor modes, ports.
pub fn compare_lines(dir: &Path, name: &str, what: &str, lines: &[String], r: &mut Report) {
    let Some(base) = load(dir, name, r) else { return };
    let base: BTreeSet<&String> = base.iter().collect();
    let now: BTreeSet<&String> = lines.iter().collect();
    let new: Vec<&&String> = now.difference(&base).collect();
    let gone: Vec<String> = base.difference(&now).map(|l| l.to_string()).collect();
    for line in &new {
        r.bad(format!("{what}: new since the last release: {line}"));
    }
    if new.is_empty() {
        r.ok(format!("{what}: {} lines, none new since the last release ({name}.txt)", lines.len()));
    }
    if !gone.is_empty() {
        r.note(format!("{what}: {} gone since the last release: {}", gone.len(), few(&gone, 8)));
    }
}

/// "5.9" → 59, so scores compare without rounding trouble
pub fn tenths(score: &str) -> i64 {
    let (whole, part) = score.split_once('.').unwrap_or((score, "0"));
    let whole: i64 = whole.parse().unwrap_or(0);
    let first: i64 = part.chars().next().and_then(|c| c.to_digit(10)).unwrap_or(0).into();
    whole * 10 + first
}

/// "unit score" lines: a unit that's new or scores more than 0.1 worse fails.
pub fn compare_scores(dir: &Path, name: &str, lines: &[String], r: &mut Report) {
    let Some(base) = load(dir, name, r) else { return };
    let split = |l: &String| l.rsplit_once(' ').map(|(u, s)| (u.to_string(), s.to_string()));
    let base: BTreeMap<String, String> = base.iter().filter_map(split).collect();
    let now: BTreeMap<String, String> = lines.iter().filter_map(split).collect();
    let (mut worse, mut better) = (0, Vec::new());
    for (unit, score) in &now {
        match base.get(unit) {
            None => {
                r.bad(format!("service exposure: {unit} ({score}) is new since the last release"));
                worse += 1;
            }
            Some(was) if tenths(score) - tenths(was) > 1 => {
                r.bad(format!("service exposure: {unit} is {score}, was {was} in the last release"));
                worse += 1;
            }
            Some(was) if tenths(was) - tenths(score) > 1 => better.push(format!("{unit} {was} → {score}")),
            Some(_) => {}
        }
    }
    if worse == 0 {
        r.ok(format!("service exposure: {} services, none new or worse than in the last release (0.1 allowed)", now.len()));
    }
    if !better.is_empty() {
        r.note(format!("service exposure: {} better than in the last release: {}", better.len(), few(&better, 6)));
    }
    let gone: Vec<String> = base.keys().filter(|u| !now.contains_key(*u)).cloned().collect();
    if !gone.is_empty() {
        r.note(format!("service exposure: {} gone since the last release: {}", gone.len(), few(&gone, 8)));
    }
}

#[cfg(test)]
mod tests {
    use super::tenths;

    #[test]
    fn scores_in_tenths() {
        assert_eq!(tenths("5.9"), 59);
        assert_eq!(tenths("10.0"), 100);
        assert_eq!(tenths("0.1"), 1);
        assert_eq!(tenths("7"), 70);
    }
}
