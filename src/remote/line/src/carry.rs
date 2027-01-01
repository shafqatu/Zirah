//! Zirah Remote for work (CONTRACT.md "Clipboard pictures and dropped
//! files"): what goes on streams of its own, so a big picture or a file never
//! holds up the keys on the control stream.
//!
//! - CLIP (either way): one copy on a clipboard, text or a PNG picture
//!   (desk "pictures"). From the app it's numbered: the Zirah says CLIP_SET
//!   once its clipboard holds it, and the app sends ⌘V/Ctrl+V only then.
//! - FILE (the app to the Zirah): one dropped file, a small header and then
//!   its bytes to the stream's end (desk "files"). The line hands it to the
//!   Zirah's file keeper (zirah-remote-files) on a socket of its own, one file
//!   at a time, and never decides where it goes or what it's called: the
//!   keeper does, inside the walls the shell gave it, and the shell decides
//!   whether it may.
//! - PRINT (the Zirah to the app): pages printed to the Zirah's printer for
//!   that computer ("On <computer>"), a small header and then a PDF to the
//!   stream's end (desk "print"); the app opens its computer's own print
//!   window and says PRINT_GOT.
//! - SEND (the Zirah to the app): one file from the Zirah's Files (Send to
//!   <computer>), a FILE's header and exactly its bytes (desk "send"); the app
//!   puts it in its computer's Downloads and says SEND_GOT.
//!   Both come to the line from the shell on a socket of its own ("print-out",
//!   `back` below), one at a time: the shell reads the pages from the Zirah's
//!   printing and the files from the person's own folders, so the line never
//!   opens anything of theirs.
use std::io;
use tokio::io::{AsyncRead, AsyncReadExt};

/// A copy's text, UTF-8 (the Zirah's clipboard keeps up to 1 MB of text)
pub const TEXT: u8 = 1;
/// A copy's picture, PNG
pub const PNG: u8 = 2;
/// The most a copy's text may be
pub const MOST_TEXT: usize = 1 << 20;
/// The most a copy's picture may be (the Zirah's clipboard reads up to 16 MB)
pub const MOST_PICTURE: usize = 16 << 20;
/// A FILE stream's header, at most
pub const MOST_HEAD: usize = 4096;
/// A file's name as the app sends it, at most (bytes, UTF-8)
pub const MOST_NAME: usize = 255;
/// The biggest file
pub const MOST_FILE: u64 = 16 << 30;
/// The most pages printed at once may be (a PDF)
pub const MOST_PRINT: u64 = 1 << 30;
/// A printed job's title, at most (bytes, UTF-8)
pub const MOST_TITLE: usize = 255;
/// Copies, at most (as the Zirah's print windows let one ask)
pub const MOST_COPIES: u32 = 999;
/// Text that goes on the control stream as CLIPBOARD (what remote-v0.1.0
/// takes); longer text goes as CLIP, to an app that does "pictures"
pub const MOST_CONTROL_TEXT: usize = 60 * 1024;

const PNG_SIGNATURE: &[u8] = b"\x89PNG\r\n\x1a\n";

/// The longest side of a picture on the clipboard, and its most pixels: a
/// PNG says its size in its first chunk, so one that would take gigabytes
/// to open is refused before anyone opens it
pub const MOST_SIDE: u32 = 16384;
pub const MOST_PIXELS: u64 = 64 << 20;

/// A PNG's width and height from its header (IHDR), if it is one
pub fn png_size(b: &[u8]) -> Option<(u32, u32)> {
    if b.len() < 33 || !b.starts_with(PNG_SIGNATURE) || &b[12..16] != b"IHDR" || b[8..12] != [0, 0, 0, 13] {
        return None;
    }
    let w = u32::from_be_bytes([b[16], b[17], b[18], b[19]]);
    let h = u32::from_be_bytes([b[20], b[21], b[22], b[23]]);
    Some((w, h))
}

/// A picture the clipboard may take: a PNG of a sensible size
pub fn good_picture(b: &[u8]) -> bool {
    b.len() <= MOST_PICTURE
        && png_size(b).is_some_and(|(w, h)| w > 0 && h > 0 && w <= MOST_SIDE && h <= MOST_SIDE && w as u64 * h as u64 <= MOST_PIXELS)
}

/// A CLIP stream's body: u32 number (the app's; 0 from the Zirah), u8 what, then the copy
pub fn clip(n: u32, what: u8, data: &[u8]) -> Vec<u8> {
    let mut v = Vec::with_capacity(5 + data.len());
    v.extend_from_slice(&n.to_be_bytes());
    v.push(what);
    v.extend_from_slice(data);
    v
}

/// A CLIP body, checked: its number, what it is and the copy
pub fn read_clip(b: &[u8]) -> Option<(u32, u8, &[u8])> {
    if b.len() < 6 {
        return None;
    }
    let n = u32::from_be_bytes([b[0], b[1], b[2], b[3]]);
    let data = &b[5..];
    match b[4] {
        TEXT if data.len() <= MOST_TEXT && std::str::from_utf8(data).is_ok() => Some((n, TEXT, data)),
        PNG if good_picture(data) => Some((n, PNG, data)),
        _ => None,
    }
}

/// A FILE stream's header (JSON): the app's number for it, the file's own
/// name (no folder: the app sends none, and the Zirah takes none) and size
#[derive(Debug, Clone, PartialEq, serde::Serialize, serde::Deserialize)]
pub struct FileHead {
    pub n: u32,
    pub name: String,
    pub size: u64,
}

impl FileHead {
    /// Well made: a name that is one (no folder, no control characters, not
    /// "." or ".."), not too long, a size the Zirah takes
    pub fn check(body: &[u8]) -> Option<FileHead> {
        let h: FileHead = serde_json::from_slice(body).ok()?;
        let good = !h.name.is_empty()
            && h.name.len() <= MOST_NAME
            && h.name != "."
            && h.name != ".."
            && !h.name.chars().any(|c| c == '/' || c == '\\' || c.is_control() || turns(c))
            && h.size <= MOST_FILE;
        good.then_some(h)
    }
}

/// A PRINT stream's header (JSON): the Zirah's number for it, the job's
/// title as the program that printed it named it, and how many copies
#[derive(Debug, Clone, PartialEq, serde::Serialize, serde::Deserialize)]
pub struct PrintHead {
    pub n: u32,
    pub title: String,
    pub copies: u32,
}

impl PrintHead {
    /// Made from what the shell says, so it's always one the app takes: the
    /// title without control characters or ones that turn it around, cut at a
    /// letter's edge; at least one copy
    pub fn new(n: u32, title: &str, copies: u32) -> PrintHead {
        let mut t: String = title.chars().filter(|&c| !c.is_control() && !turns(c)).collect();
        while t.len() > MOST_TITLE {
            t.pop();
        }
        PrintHead { n, title: t, copies: copies.clamp(1, MOST_COPIES) }
    }

    /// Well made (the app's end)
    pub fn check(body: &[u8]) -> Option<PrintHead> {
        let h: PrintHead = serde_json::from_slice(body).ok()?;
        let good = h.title.len() <= MOST_TITLE
            && !h.title.chars().any(|c| c.is_control() || turns(c))
            && (1..=MOST_COPIES).contains(&h.copies);
        good.then_some(h)
    }
}

/// A PDF, whole: it starts as one, and its last 1024 bytes hold its end
/// mark (a PDF cut short on the way has none)
pub fn whole_pdf(start: &[u8], tail: &[u8]) -> bool {
    let tail = &tail[tail.len().saturating_sub(1024)..];
    start.starts_with(b"%PDF-") && tail.windows(5).any(|w| w == b"%%EOF")
}

/// Characters that turn text around or break it in two where it's shown
/// ("invoice<U+202E>fdp.exe" shows as "invoiceexe.pdf"): the bidi embeddings,
/// overrides and isolates, the marks, line and paragraph separators, the
/// interlinear annotations and the byte-order mark. Never in a file's name
/// (the Zirah's file keeper makes them "_" too); the joiners Urdu, Persian and
/// emoji need stay
pub fn turns(c: char) -> bool {
    matches!(c, '\u{061C}' | '\u{200E}' | '\u{200F}' | '\u{202A}'..='\u{202E}' | '\u{2066}'..='\u{2069}' | '\u{2028}' | '\u{2029}' | '\u{FEFF}' | '\u{FFF9}'..='\u{FFFB}')
}

/// A file's name as this computer has it, made one the Zirah takes: the last
/// part only, no control characters or slashes, at most MOST_NAME bytes
/// (cut at a letter's edge, the extension kept)
pub fn plain_name(name: &str) -> String {
    let last = name.rsplit(['/', '\\']).next().unwrap_or("");
    let mut s: String = last.chars().filter(|&c| !c.is_control() && !turns(c)).collect();
    if s == "." || s == ".." {
        s.clear();
    }
    if s.len() > MOST_NAME {
        let ext = s.rfind('.').map(|i| s[i..].to_string()).filter(|e| e.len() <= 16).unwrap_or_default();
        let mut base = s[..s.len() - ext.len()].to_string();
        while base.len() + ext.len() > MOST_NAME {
            base.pop();
        }
        s = base + &ext;
    }
    if s.is_empty() {
        "file".into()
    } else {
        s
    }
}

/// The first message's length and kind on a stream of its own (wire.rs
/// framing), before its body: a FILE's header is small, a CLIP isn't
pub async fn read_head<R: AsyncRead + Unpin>(r: &mut R) -> io::Result<(u8, usize)> {
    let mut head = [0u8; 5];
    r.read_exact(&mut head).await?;
    let len = u32::from_be_bytes([head[0], head[1], head[2], head[3]]) as usize;
    if len == 0 {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "empty"));
    }
    Ok((head[4], len - 1))
}

/// Between the line and the Zirah's file keeper (zirah-remote-files; its
/// socket comes from the shell, "files"): wire.rs framing, each message's
/// body starting with the file's u32 number
pub mod keeper {
    /// line → keeper: JSON {"name", "size"} after the number: may it come?
    pub const FILE: u8 = 0x01;
    /// line → keeper: a piece of it (at most PIECE bytes)
    pub const DATA: u8 = 0x02;
    /// line → keeper: that was all of it
    pub const END: u8 = 0x03;
    /// line → keeper: it won't come after all (the app stopped, or sent more than it said)
    pub const DROP: u8 = 0x04;
    /// keeper → line: send it
    pub const READY: u8 = 0x05;
    /// keeper → line: u8 ok, then why (ASCII: room, big, many, locked, off, short, error): it's there, or not
    pub const GOT: u8 = 0x06;
    /// A piece, at most
    pub const PIECE: usize = 256 * 1024;
    /// The longest message from the keeper
    pub const MOST_ANSWER: usize = 64;

    /// The reasons a keeper may give (anything else reads as "error")
    pub fn why(w: &str) -> &'static str {
        match w {
            "room" => "room",
            "big" => "big",
            "many" => "many",
            "locked" => "locked",
            "off" => "off",
            "short" => "short",
            _ => "error",
        }
    }

    pub fn numbered(n: u32, rest: &[u8]) -> Vec<u8> {
        let mut v = Vec::with_capacity(4 + rest.len());
        v.extend_from_slice(&n.to_be_bytes());
        v.extend_from_slice(rest);
        v
    }
}

/// Between the shell and the line, for what goes to the app (the shell's
/// "print-out" socket): wire.rs framing, each message's body starting with
/// the shell's u32 number for it, one at a time
pub mod back {
    use std::sync::atomic::{AtomicU32, Ordering};
    use std::time::Duration;

    /// How long a file sent from the Zirah (Send to) may wait at the app:
    /// for the person's Accept before any of it is read (the app reads none
    /// of it until then), for room for each piece meanwhile, and for the
    /// app's word after its end. The shell's kSendWaitMs (remoteprint.cpp) is
    /// the same (a test reads it); the app's Accept card gives up a tenth
    /// sooner, so its word comes in time
    pub const SEND_WAIT: Duration = Duration::from_secs(600);
    /// Pages: the most a piece waits for room at the app (they're read as they come)
    pub const PRINT_STALL: Duration = Duration::from_secs(120);

    static CLOCK: AtomicU32 = AtomicU32::new(1);
    /// SEND_WAIT, or a shorter one for a check (shorter_clock)
    pub fn send_wait() -> Duration {
        SEND_WAIT / CLOCK.load(Ordering::Relaxed).max(1)
    }
    /// PRINT_STALL, the same way
    pub fn print_stall() -> Duration {
        PRINT_STALL / CLOCK.load(Ordering::Relaxed).max(1)
    }
    /// For the checks only: these waits `by` times shorter (1: as they are)
    #[doc(hidden)]
    pub fn shorter_clock(by: u32) {
        CLOCK.store(by.max(1), Ordering::Relaxed);
    }

    /// shell → line: JSON {"what": "print", "title", "copies"} or
    /// {"what": "send", "name", "size"} after the number: it starts
    pub const START: u8 = 0x01;
    /// shell → line: a piece of it (at most PIECE bytes)
    pub const DATA: u8 = 0x02;
    /// shell → line: that was all of it
    pub const END: u8 = 0x03;
    /// shell → line: it won't come after all (stopped, or the file changed)
    pub const DROP: u8 = 0x04;
    /// line → shell: u8 ok, then why (ASCII: room, big, short, busy, off,
    /// stopped, error)
    pub const GOT: u8 = 0x06;
    /// A piece, at most
    pub const PIECE: usize = 256 * 1024;
    /// The longest START
    pub const MOST_START: usize = 4096;

    /// The reasons the app may give (anything else reads as "error")
    pub fn why(w: &str) -> &'static str {
        match w {
            "room" => "room",
            "big" => "big",
            "short" => "short",
            "busy" => "busy",
            "off" => "off",
            "stopped" => "stopped",
            _ => "error",
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // The shell's Send to wait is this one, so they can't drift apart (its
    // file from the tree around this crate, or where the build says: the
    // build VM tests a copy of it, src/remotedesktop/CMakeLists.txt)
    #[test]
    fn send_wait_is_the_shells() {
        let dir = std::env::var("ZIRAH_SHELL_DIR").unwrap_or_else(|_| concat!(env!("CARGO_MANIFEST_DIR"), "/../../shell").into());
        let shell = std::fs::read_to_string(format!("{dir}/remoteprint.cpp")).expect("the shell's remoteprint.cpp (ZIRAH_SHELL_DIR)");
        let line = shell.lines().find(|l| l.starts_with("constexpr qint64 kSendWaitMs = ")).expect("kSendWaitMs in remoteprint.cpp");
        let ms: u128 = line.trim_start_matches("constexpr qint64 kSendWaitMs = ").trim_end_matches(';').parse().unwrap();
        assert_eq!(ms, back::SEND_WAIT.as_millis());
        assert!(back::PRINT_STALL < back::SEND_WAIT);
        assert_eq!(back::send_wait(), back::SEND_WAIT);
    }

    fn png(w: u32, h: u32) -> Vec<u8> {
        let mut v = PNG_SIGNATURE.to_vec();
        v.extend_from_slice(&[0, 0, 0, 13]);
        v.extend_from_slice(b"IHDR");
        v.extend_from_slice(&w.to_be_bytes());
        v.extend_from_slice(&h.to_be_bytes());
        v.extend_from_slice(&[8, 6, 0, 0, 0, 0, 0, 0, 0]);
        v
    }

    #[test]
    fn pictures_of_a_sensible_size_only() {
        assert_eq!(png_size(&png(640, 480)), Some((640, 480)));
        assert!(good_picture(&png(3840, 2160)));
        assert!(!good_picture(&png(0, 10)));
        assert!(!good_picture(&png(20000, 10)));
        assert!(!good_picture(&png(16384, 16384)), "256 million pixels");
        assert!(!good_picture(b"GIF89a................................"));
        let mut lie = png(10, 10);
        lie[12..16].copy_from_slice(b"IDAT");
        assert!(!good_picture(&lie));
    }

    #[test]
    fn a_clip_says_what_it_is() {
        let b = clip(7, TEXT, "héllo".as_bytes());
        assert_eq!(read_clip(&b), Some((7, TEXT, "héllo".as_bytes())));
        assert_eq!(read_clip(&clip(1, TEXT, &[0xff, 0xfe])), None, "not UTF-8");
        assert_eq!(read_clip(&clip(1, 9, b"x")), None);
        assert_eq!(read_clip(&clip(1, TEXT, b"")), None, "empty");
        let p = png(2, 2);
        assert_eq!(read_clip(&clip(3, PNG, &p)), Some((3, PNG, &p[..])));
        assert_eq!(read_clip(&clip(3, PNG, b"not a picture at all, not even close")), None);
    }

    #[test]
    fn a_file_is_only_a_name_and_a_size() {
        let ok = |s: &str| FileHead::check(s.as_bytes());
        assert_eq!(ok(r#"{"n":1,"name":"report.pdf","size":10}"#), Some(FileHead { n: 1, name: "report.pdf".into(), size: 10 }));
        assert_eq!(ok(r#"{"n":1,"name":"../.bashrc","size":10}"#), None);
        assert_eq!(ok(r#"{"n":1,"name":"a\\b","size":10}"#), None);
        assert_eq!(ok(r#"{"n":1,"name":"..","size":10}"#), None);
        assert_eq!(ok(r#"{"n":1,"name":"","size":10}"#), None);
        assert_eq!(ok(r#"{"n":1,"name":"a\nb","size":10}"#), None);
        assert_eq!(ok(&format!(r#"{{"n":1,"name":"{}","size":10}}"#, "x".repeat(256))), None);
        assert_eq!(ok(r#"{"n":1,"name":"big.iso","size":17179869185}"#), None);
        assert_eq!(ok(r#"{"n":1,"name":"x"}"#), None, "no size");
    }

    #[test]
    fn a_print_is_a_title_and_copies() {
        let h = PrintHead::new(3, "Quarterly\u{7} report\u{202E}fdp.exe\n", 0);
        assert_eq!(h, PrintHead { n: 3, title: "Quarterly reportfdp.exe".into(), copies: 1 });
        assert_eq!(PrintHead::check(serde_json::to_string(&h).unwrap().as_bytes()), Some(h));
        assert_eq!(PrintHead::new(1, &"é".repeat(200), 5000).copies, MOST_COPIES);
        assert!(PrintHead::new(1, &"é".repeat(200), 2).title.len() <= MOST_TITLE);
        assert!(PrintHead::check(br#"{"n":1,"title":"a\nb","copies":1}"#).is_none());
        assert!(PrintHead::check(br#"{"n":1,"title":"a","copies":0}"#).is_none());
        assert!(PrintHead::check(br#"{"n":1,"title":"a"}"#).is_none());
    }

    #[test]
    fn a_pdf_cut_short_is_seen() {
        let mut pdf = b"%PDF-1.7\n1 0 obj\n".to_vec();
        pdf.extend(std::iter::repeat_n(b'x', 5000));
        pdf.extend_from_slice(b"\nstartxref\n123\n%%EOF\n");
        assert!(whole_pdf(&pdf[..16], &pdf));
        assert!(!whole_pdf(&pdf[..16], &pdf[..pdf.len() - 8]), "cut short");
        assert!(!whole_pdf(b"%!PS-Adobe", &pdf), "not a PDF");
        let mut far = pdf.clone();
        far.extend(std::iter::repeat_n(b' ', 2000));
        assert!(!whole_pdf(&far[..16], &far), "its end mark too far from the end");
        assert_eq!(back::why("room"), "room");
        assert_eq!(back::why("anything"), "error");
    }

    #[test]
    fn names_made_plain() {
        assert_eq!(plain_name("/Users/alex/Desktop/report.pdf"), "report.pdf");
        assert_eq!(plain_name("C:\\Users\\alex\\notes.txt"), "notes.txt");
        assert_eq!(plain_name("a\u{7}b\nc.txt"), "abc.txt");
        assert_eq!(plain_name(".."), "file");
        // (turned around where it's shown: never)
        assert_eq!(plain_name("invoice\u{202E}fdp.exe"), "invoicefdp.exe");
        assert_eq!(plain_name("\u{2067}a\u{2069}\u{2028}b"), "ab");
        assert_eq!(plain_name("\u{645}\u{6CC}\u{200C}\u{6BA}.txt"), "\u{645}\u{6CC}\u{200C}\u{6BA}.txt");
        assert!(FileHead::check(br#"{"n":1,"name":"a\u202eb","size":1}"#).is_none());
        assert_eq!(plain_name("/"), "file");
        let long = format!("{}.tar.gz", "é".repeat(200));
        let p = plain_name(&long);
        assert!(p.len() <= MOST_NAME && p.ends_with(".gz") && p.starts_with('é'), "{p}");
        assert!(FileHead::check(serde_json::to_string(&FileHead { n: 1, name: p, size: 1 }).unwrap().as_bytes()).is_some());
    }
}
