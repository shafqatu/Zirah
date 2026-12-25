//! The output, in scripts/release-check.sh's words: "  ok: …" lines on
//! stdout, "  RELEASE CHECK FAILED: …" on stderr, and "  note: …" for what is
//! only told (counts, lines that went away).

pub struct Report {
    pub failed: bool,
    list_all: bool,
}

impl Report {
    pub fn new(list_all: bool) -> Report {
        Report { failed: false, list_all }
    }

    pub fn ok(&self, msg: impl AsRef<str>) {
        println!("  ok: {}", msg.as_ref());
    }

    pub fn note(&self, msg: impl AsRef<str>) {
        println!("  note: {}", msg.as_ref());
    }

    pub fn bad(&mut self, msg: impl AsRef<str>) {
        eprintln!("  RELEASE CHECK FAILED: {}", msg.as_ref());
        self.failed = true;
    }

    /// The first few of a list of names, or all of them with --list-all.
    pub fn some(&self, names: &[String]) -> String {
        few(names, if self.list_all { usize::MAX } else { 6 })
    }
}

/// "a, b, c and 12 more"
pub fn few(names: &[String], most: usize) -> String {
    let shown: Vec<&str> = names.iter().take(most).map(String::as_str).collect();
    let mut s = shown.join(", ");
    if names.len() > shown.len() {
        s += &format!(" and {} more", names.len() - shown.len());
    }
    s
}
