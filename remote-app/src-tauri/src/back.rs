//! What the Zirah sends this computer, for work (desk "print" and "send";
//! src/remote/CONTRACT.md "Printing and files back"). One at a time, as the
//! Zirah sends them:
//!
//!   - Pages printed there to "On <this computer>": a PDF, kept in this app's
//!     own cache folder. On a Mac the window's own print sheet opens with it
//!     (PDFKit), the copies asked for set; on Windows and Linux it opens in
//!     the computer's PDF app, to print from there (the copies are the
//!     person's to set again). Kept a day at most.
//!   - Files sent there (Files › Send to): into this computer's Downloads,
//!     under their own name made one this system takes, never in place of
//!     one already there ("name (2).txt"), marked as from elsewhere as the
//!     system marks downloads.
//!
//! Nothing it sends names a folder here: the PDF's place is this app's own,
//! a file's is Downloads, and its name is only ever a name. The page hears:
//!
//!   incoming      {"n", "name", "size"}           a file starts coming
//!   incomingGot   {"n", "got"}                    a few times a second
//!   incomingDone  {"n", "ok", "why"}              (why: room, big, short, stopped, error, gone)
//!   printing      {"n", "title", "ok", "why"}     its print window opened, or why not
//!                                                 (why: busy, big, short, room, error, gone)
use line::app::{Incoming, Session};
use line::carry;
use line::wire::kind;
use serde_json::json;
use std::collections::{HashMap, HashSet};
use std::io::{ErrorKind, Write};
use std::path::{Path, PathBuf};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant, SystemTime};
use tauri::ipc::{Channel, InvokeResponseBody};
use tauri::{AppHandle, Manager};

/// How long one read may wait for the Zirah (it gives up on its side after 120 s)
const STALL: Duration = Duration::from_secs(150);
/// How long a PDF printed here is kept
const KEEP: Duration = Duration::from_secs(24 * 3600);

#[derive(Default)]
pub struct Back {
    /// Files coming that the person stopped
    stopped: Mutex<HashSet<u32>>,
    /// Files put in Downloads (for Show): only what this wrote
    placed: Mutex<HashMap<u32, PathBuf>>,
}

fn msg(v: serde_json::Value) -> InvokeResponseBody {
    crate::json_msg(v)
}

impl Back {
    pub fn stop(&self, n: u32) {
        let mut s = self.stopped.lock().unwrap();
        if s.len() < 64 {
            s.insert(n);
        }
    }

    /// Where file `n` went, when it went there
    pub fn placed(&self, n: u32) -> Option<PathBuf> {
        self.placed.lock().unwrap().get(&n).cloned()
    }

    /// Pages printed on the Zirah: spooled here, then this computer's print window
    pub async fn print(self: Arc<Self>, app: AppHandle, session: Arc<Session>, events: Channel<InvokeResponseBody>, n: u32, title: String, copies: u32, mut from: Incoming) {
        let (ok, why) = match spool(&app, n, &title, &mut from).await {
            Ok(pdf) => show(&app, pdf, &title, copies).await,
            Err(why) => (false, why),
        };
        let _ = session.got(kind::PRINT_GOT, n, ok, why).await;
        let _ = events.send(msg(json!({"type": "printing", "n": n, "title": title, "ok": ok, "why": why})));
    }

    /// A file sent from the Zirah: into Downloads
    pub async fn receive(self: Arc<Self>, session: Arc<Session>, events: Channel<InvokeResponseBody>, n: u32, name: String, size: u64, mut from: Incoming) {
        let here = here_name(&name);
        let _ = events.send(msg(json!({"type": "incoming", "n": n, "name": here, "size": size})));
        let (ok, why) = match self.take(n, &here, size, &mut from, &events).await {
            Ok(path) => {
                self.placed.lock().unwrap().insert(n, path);
                (true, "")
            }
            Err(why) => (false, why),
        };
        self.stopped.lock().unwrap().remove(&n);
        let _ = session.got(kind::SEND_GOT, n, ok, why).await;
        let _ = events.send(msg(json!({"type": "incomingDone", "n": n, "ok": ok, "why": why})));
    }

    async fn take(&self, n: u32, here: &str, size: u64, from: &mut Incoming, events: &Channel<InvokeResponseBody>) -> Result<PathBuf, &'static str> {
        let dir = crate::update::downloads().ok_or("error")?;
        let stamp = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
        let part = dir.join(format!(".zirah-remote-{n}-{stamp}.part"));
        let mut file = private_file(&part).map_err(|e| if full(&e) { "room" } else { "error" })?;
        let mut got = 0u64;
        let mut told = Instant::now();
        let mut buf = vec![0u8; carry::back::PIECE];
        let failed = |why: &'static str, part: &Path| {
            let _ = std::fs::remove_file(part);
            Err(why)
        };
        loop {
            if self.stopped.lock().unwrap().contains(&n) {
                from.stop();
                return failed("stopped", &part);
            }
            let read = match tokio::time::timeout(STALL, from.read(&mut buf)).await {
                Ok(Ok(r)) => r,
                Ok(Err(_)) => return failed("gone", &part),
                Err(_) => {
                    from.stop();
                    return failed("error", &part);
                }
            };
            let Some(k) = read else { break };
            got += k as u64;
            if got > size {
                from.stop();
                return failed("error", &part);
            }
            if let Err(e) = file.write_all(&buf[..k]) {
                from.stop();
                return failed(if full(&e) { "room" } else { "error" }, &part);
            }
            if told.elapsed() >= Duration::from_millis(250) {
                told = Instant::now();
                let _ = events.send(msg(json!({"type": "incomingGot", "n": n, "got": got})));
            }
        }
        if got < size {
            return failed("short", &part);
        }
        if let Err(e) = file.sync_all() {
            return failed(if full(&e) { "room" } else { "error" }, &part);
        }
        drop(file);
        // (marked before it has its name: the name never shows a file without it)
        mark(&part);
        let Some(placed) = place(&part, &dir, here) else { return failed("error", &part) };
        Ok(placed)
    }
}

/// A full disk (or the person's share of it)
fn full(e: &std::io::Error) -> bool {
    matches!(e.kind(), ErrorKind::StorageFull | ErrorKind::QuotaExceeded)
}

/// A new file only this person reads (never one that's there)
fn private_file(path: &Path) -> std::io::Result<std::fs::File> {
    let mut o = std::fs::OpenOptions::new();
    o.write(true).create_new(true);
    #[cfg(unix)]
    {
        use std::os::unix::fs::OpenOptionsExt;
        o.mode(0o600);
    }
    o.open(path)
}

/// The file's name as this system takes it: the line made it one name (no
/// folder, no control characters); this also leaves out what Windows reads
/// as a stream or a device (a "name:stream" would put it somewhere else), and
/// a leading dot (it would be hidden)
pub fn here_name(name: &str) -> String {
    let plain = carry::plain_name(name);
    let mut s: String = plain.chars().map(|c| if "<>:\"|?*".contains(c) { '_' } else { c }).collect();
    s = s.trim_start_matches('.').trim_end_matches(['.', ' ']).to_string();
    let stem = s.split('.').next().unwrap_or("").trim_end().to_uppercase();
    let numbered = |p: &str| stem.strip_prefix(p).is_some_and(|d| matches!(d, "0" | "1" | "2" | "3" | "4" | "5" | "6" | "7" | "8" | "9" | "¹" | "²" | "³"));
    let device = matches!(stem.as_str(), "CON" | "PRN" | "AUX" | "NUL" | "CONIN$" | "CONOUT$") || numbered("COM") || numbered("LPT");
    if device {
        s.insert(0, '_');
    }
    if s.is_empty() {
        "file".into()
    } else {
        s
    }
}

/// "name.txt", then "name (2).txt", "name (3).txt"…
fn numbered(here: &str, i: u32) -> String {
    if i < 2 {
        return here.to_string();
    }
    match here.rfind('.').filter(|&d| d > 0 && here.len() - d <= 16) {
        Some(d) => format!("{} ({i}){}", &here[..d], &here[d..]),
        None => format!("{here} ({i})"),
    }
}

/// The whole file under its name, never in place of one that's there: a
/// hard link fails when the name's taken (then the next number), and the
/// part goes once it's in place. A drive without links (as some are) gets a
/// copy into a new file instead: a rename could replace one
fn place(part: &Path, dir: &Path, here: &str) -> Option<PathBuf> {
    let mut links = true;
    for i in 1..=999 {
        let to = dir.join(numbered(here, i));
        if links {
            match std::fs::hard_link(part, &to) {
                Ok(()) => {
                    let _ = std::fs::remove_file(part);
                    return Some(to);
                }
                Err(e) if e.kind() == ErrorKind::AlreadyExists => continue,
                Err(_) => links = false,
            }
        }
        let mut new = match private_file(&to) {
            Ok(f) => f,
            Err(e) if e.kind() == ErrorKind::AlreadyExists => continue,
            Err(_) => return None,
        };
        let copied = std::fs::File::open(part).and_then(|mut from| std::io::copy(&mut from, &mut new)).and_then(|_| new.sync_all());
        drop(new);
        if copied.is_err() {
            let _ = std::fs::remove_file(&to);
            return None;
        }
        mark(&to);
        let _ = std::fs::remove_file(part);
        return Some(to);
    }
    None
}

/// From elsewhere, as the system marks downloads: on a Mac quarantined (it
/// asks before an app from it first opens), on Windows of the internet's zone
fn mark(path: &Path) {
    #[cfg(target_os = "macos")]
    {
        use std::os::unix::ffi::OsStrExt;
        extern "C" {
            fn setxattr(path: *const std::ffi::c_char, name: *const std::ffi::c_char, value: *const std::ffi::c_void, size: usize, position: u32, options: i32) -> i32;
        }
        let secs = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
        let value = format!("0081;{secs:08x};Zirah Remote;");
        if let Ok(p) = std::ffi::CString::new(path.as_os_str().as_bytes()) {
            // XATTR_NOFOLLOW: the file itself
            unsafe { setxattr(p.as_ptr(), c"com.apple.quarantine".as_ptr(), value.as_ptr().cast(), value.len(), 0, 1) };
        }
    }
    #[cfg(windows)]
    {
        let mut stream = path.as_os_str().to_os_string();
        stream.push(":Zone.Identifier");
        let _ = std::fs::write(PathBuf::from(stream), b"[ZoneTransfer]\r\nZoneId=3\r\n");
    }
    #[cfg(not(any(target_os = "macos", windows)))]
    let _ = path;
}

/// The PDF, whole, in this app's own folder for it (its old ones swept)
async fn spool(app: &AppHandle, n: u32, title: &str, from: &mut Incoming) -> Result<PathBuf, &'static str> {
    let Ok(cache) = app.path().app_cache_dir() else {
        from.stop();
        return Err("error");
    };
    let dir = cache.join("print");
    sweep(&dir);
    let stamp = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
    // (its own folder, so the PDF app shows the job's title as its name)
    let one = dir.join(format!("{n}-{stamp}"));
    let made = std::fs::create_dir_all(&one).and_then(|()| private_dir(&dir)).and_then(|()| private_dir(&one));
    if made.is_err() {
        from.stop();
        return Err("error");
    }
    let shown = if title.trim().is_empty() { "Printed on the Zirah".to_string() } else { here_name(title) };
    let mut base: String = shown.trim_end_matches(".pdf").to_string();
    while base.len() > 120 {
        base.pop();
    }
    let path = one.join(format!("{base}.pdf"));
    let gone = |why: &'static str| {
        let _ = std::fs::remove_dir_all(&one);
        Err(why)
    };
    let mut file = match private_file(&path) {
        Ok(f) => f,
        Err(e) => {
            from.stop();
            return gone(if full(&e) { "room" } else { "error" });
        }
    };
    let mut buf = vec![0u8; carry::back::PIECE];
    let mut start = Vec::with_capacity(16);
    let mut tail: Vec<u8> = Vec::with_capacity(2048);
    let mut got = 0u64;
    loop {
        let read = match tokio::time::timeout(STALL, from.read(&mut buf)).await {
            Ok(Ok(r)) => r,
            Ok(Err(_)) => return gone("gone"),
            Err(_) => {
                from.stop();
                return gone("error");
            }
        };
        let Some(k) = read else { break };
        got += k as u64;
        if got > carry::MOST_PRINT {
            from.stop();
            return gone("big");
        }
        if start.len() < 16 {
            start.extend_from_slice(&buf[..k.min(16 - start.len())]);
        }
        tail.extend_from_slice(&buf[..k]);
        if tail.len() > 1024 {
            tail.drain(..tail.len() - 1024);
        }
        if let Err(e) = file.write_all(&buf[..k]) {
            from.stop();
            return gone(if full(&e) { "room" } else { "error" });
        }
    }
    if !carry::whole_pdf(&start, &tail) {
        return gone("short");
    }
    if file.sync_all().is_err() {
        return gone("error");
    }
    Ok(path)
}

#[cfg(unix)]
fn private_dir(dir: &Path) -> std::io::Result<()> {
    use std::os::unix::fs::PermissionsExt;
    std::fs::set_permissions(dir, std::fs::Permissions::from_mode(0o700))
}
#[cfg(not(unix))]
fn private_dir(_: &Path) -> std::io::Result<()> {
    Ok(())
}

/// The PDFs printed here more than a day ago
fn sweep(dir: &Path) {
    let Ok(list) = std::fs::read_dir(dir) else { return };
    for e in list.flatten().take(1000) {
        let old = e.metadata().and_then(|m| m.modified()).ok().and_then(|t| t.elapsed().ok()).is_some_and(|age| age > KEEP);
        if old && e.file_type().is_ok_and(|t| t.is_dir() && !t.is_symlink()) {
            let _ = std::fs::remove_dir_all(e.path());
        }
    }
}

/// This computer's print window with the PDF: ("", ok) or why not
async fn show(app: &AppHandle, pdf: PathBuf, title: &str, copies: u32) -> (bool, &'static str) {
    #[cfg(target_os = "macos")]
    {
        let (tx, rx) = tokio::sync::oneshot::channel();
        let window = app.get_webview_window("main");
        let title = title.to_string();
        let ran = app.run_on_main_thread(move || {
            let win = window.and_then(|w| w.ns_window().ok()).unwrap_or(std::ptr::null_mut());
            let _ = tx.send(mac::print(win, &pdf, &title, copies));
        });
        if ran.is_err() {
            return (false, "error");
        }
        match rx.await {
            Ok(Ok(())) => (true, ""),
            Ok(Err(why)) => (false, why),
            Err(_) => (false, "error"),
        }
    }
    #[cfg(not(target_os = "macos"))]
    {
        let _ = (app, title, copies);
        // (one PDF app window every two seconds at most)
        static LAST: Mutex<Option<Instant>> = Mutex::new(None);
        {
            let mut last = LAST.lock().unwrap();
            if last.is_some_and(|t| t.elapsed() < Duration::from_secs(2)) {
                return (false, "busy");
            }
            *last = Some(Instant::now());
        }
        // The computer's PDF app has it: it prints from its own print window
        let opened = if cfg!(windows) {
            std::process::Command::new("explorer").arg(&pdf).spawn()
        } else {
            std::process::Command::new("xdg-open").arg(&pdf).spawn()
        };
        match opened {
            Ok(_) => (true, ""),
            Err(_) => (false, "error"),
        }
    }
}

/// The window's own print sheet, through PDFKit and AppKit by the Objective-C runtime
#[cfg(target_os = "macos")]
mod mac {
    use std::ffi::{c_void, CStr, CString};
    use std::path::Path;
    use std::sync::Mutex;

    type Id = *mut c_void;

    #[link(name = "objc")]
    extern "C" {
        fn objc_getClass(name: *const std::ffi::c_char) -> Id;
        fn sel_registerName(name: *const std::ffi::c_char) -> Id;
        fn objc_msgSend();
        fn objc_autoreleasePoolPush() -> *mut c_void;
        fn objc_autoreleasePoolPop(pool: *mut c_void);
    }
    #[link(name = "AppKit", kind = "framework")]
    extern "C" {
        static NSPrintCopies: Id;
    }
    #[link(name = "PDFKit", kind = "framework")]
    extern "C" {}

    /// kPDFPrintPageScaleDownToFit: bigger pages made to fit, smaller ones kept
    const SCALE_DOWN: isize = 2;

    fn class(name: &CStr) -> Id {
        unsafe { objc_getClass(name.as_ptr()) }
    }
    fn sel(name: &CStr) -> Id {
        unsafe { sel_registerName(name.as_ptr()) }
    }
    // objc_msgSend, called as each method is declared (arm64 has no varargs here)
    unsafe fn id0(o: Id, s: &CStr) -> Id {
        let f: extern "C" fn(Id, Id) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s))
    }
    unsafe fn id1(o: Id, s: &CStr, a: Id) -> Id {
        let f: extern "C" fn(Id, Id, Id) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s), a)
    }
    unsafe fn void1(o: Id, s: &CStr, a: Id) {
        let f: extern "C" fn(Id, Id, Id) = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s), a)
    }
    unsafe fn void2(o: Id, s: &CStr, a: Id, b: Id) {
        let f: extern "C" fn(Id, Id, Id, Id) = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s), a, b)
    }
    unsafe fn void_bool(o: Id, s: &CStr, a: bool) {
        let f: extern "C" fn(Id, Id, i8) = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s), a as i8)
    }
    unsafe fn string(s: &str) -> Id {
        let Ok(c) = CString::new(s) else { return std::ptr::null_mut() };
        let f: extern "C" fn(Id, Id, *const std::ffi::c_char) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(class(c"NSString"), sel(c"stringWithUTF8String:"), c.as_ptr())
    }
    unsafe fn number(n: u32) -> Id {
        let f: extern "C" fn(Id, Id, u32) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(class(c"NSNumber"), sel(c"numberWithUnsignedInt:"), n)
    }
    unsafe fn op_for(doc: Id, info: Id) -> Id {
        let f: extern "C" fn(Id, Id, Id, isize, i8) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(doc, sel(c"printOperationForPrintInfo:scalingMode:autoRotate:"), info, SCALE_DOWN, 1)
    }
    unsafe fn run_sheet(op: Id, window: Id) {
        let f: extern "C" fn(Id, Id, Id, Id, Id, *mut c_void) = std::mem::transmute(objc_msgSend as *const c_void);
        f(op, sel(c"runOperationModalForWindow:delegate:didRunSelector:contextInfo:"), window, std::ptr::null_mut(), std::ptr::null_mut(), std::ptr::null_mut())
    }

    struct Pool(*mut c_void);
    impl Pool {
        fn new() -> Pool {
            Pool(unsafe { objc_autoreleasePoolPush() })
        }
    }
    impl Drop for Pool {
        fn drop(&mut self) {
            unsafe { objc_autoreleasePoolPop(self.0) }
        }
    }

    /// The last print's document and operation, kept while its sheet may be
    /// open (let go at the next print, once no sheet is)
    struct Kept(usize, usize);
    static KEPT: Mutex<Option<Kept>> = Mutex::new(None);

    /// The document and its print operation, the copies set (retained: the caller lets go)
    pub(super) unsafe fn prepare(pdf: &Path, title: &str, copies: u32) -> Option<(Id, Id)> {
        let path = string(pdf.to_str()?);
        if path.is_null() {
            return None;
        }
        let url = id1(class(c"NSURL"), c"fileURLWithPath:", path);
        let doc = id1(id0(class(c"PDFDocument"), c"alloc"), c"initWithURL:", url);
        if doc.is_null() {
            return None;
        }
        // (the person's own settings for this app, the copies the Zirah asked for)
        let info = id0(id0(class(c"NSPrintInfo"), c"sharedPrintInfo"), c"copy");
        let dict = id0(info, c"dictionary");
        void2(dict, c"setObject:forKey:", number(copies), NSPrintCopies);
        let op = op_for(doc, info);
        id0(info, c"release");
        if op.is_null() {
            id0(doc, c"release");
            return None;
        }
        id0(op, c"retain");
        let job = string(title);
        if !job.is_null() {
            void1(op, c"setJobTitle:", job);
        }
        void_bool(op, c"setShowsPrintPanel:", true);
        void_bool(op, c"setShowsProgressPanel:", true);
        Some((doc, op))
    }

    /// How many copies the operation will print (for the tests)
    #[cfg(test)]
    pub(super) unsafe fn copies_of(op: Id) -> i64 {
        let info = id0(op, c"printInfo");
        let n = id1(id0(info, c"dictionary"), c"objectForKey:", NSPrintCopies);
        let f: extern "C" fn(Id, Id) -> i64 = std::mem::transmute(objc_msgSend as *const c_void);
        if n.is_null() {
            0
        } else {
            f(n, sel(c"longLongValue"))
        }
    }
    #[cfg(test)]
    pub(super) unsafe fn release(o: Id) {
        id0(o, c"release");
    }

    /// On the main thread: the sheet on `window`, or why not
    pub fn print(window: Id, pdf: &Path, title: &str, copies: u32) -> Result<(), &'static str> {
        let _pool = Pool::new();
        unsafe {
            if window.is_null() {
                return Err("error");
            }
            // One at a time: a sheet open already (this one's, or another) says so
            if !id0(window, c"attachedSheet").is_null() {
                return Err("busy");
            }
            let mut kept = KEPT.lock().unwrap();
            if let Some(Kept(doc, op)) = kept.take() {
                id0(op as Id, c"release");
                id0(doc as Id, c"release");
            }
            let Some((doc, op)) = prepare(pdf, title, copies) else { return Err("error") };
            run_sheet(op, window);
            *kept = Some(Kept(doc as usize, op as usize));
        }
        Ok(())
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn names_this_system_takes() {
        assert_eq!(here_name("report.pdf"), "report.pdf");
        assert_eq!(here_name("../../.profile"), "profile");
        assert_eq!(here_name("a:b.txt"), "a_b.txt", "never a Windows stream");
        assert_eq!(here_name("what?<now>|*.txt"), "what__now___.txt");
        assert_eq!(here_name("CON.txt"), "_CON.txt");
        assert_eq!(here_name("com7"), "_com7");
        assert_eq!(here_name("LPT².txt"), "_LPT².txt");
        assert_eq!(here_name("conout$"), "_conout$");
        assert_eq!(here_name("COM10.txt"), "COM10.txt");
        assert_eq!(here_name("computer.txt"), "computer.txt");
        assert_eq!(here_name("trailing. . "), "trailing");
        assert_eq!(here_name("..."), "file");
        assert_eq!(here_name("a\u{202E}fdp.exe"), "afdp.exe", "no letters that turn it around");
    }

    #[test]
    fn numbers_for_names_taken() {
        assert_eq!(numbered("a.txt", 1), "a.txt");
        assert_eq!(numbered("a.txt", 2), "a (2).txt");
        assert_eq!(numbered("archive.tar.gz", 3), "archive.tar (3).gz");
        assert_eq!(numbered("README", 2), "README (2)");
        assert_eq!(numbered("x.averyveryverylongextension", 2), "x.averyveryverylongextension (2)");
    }

    fn scratch(what: &str) -> PathBuf {
        let d = std::env::temp_dir().join(format!("zirah-remote-back-{what}-{}", std::process::id()));
        let _ = std::fs::remove_dir_all(&d);
        std::fs::create_dir_all(&d).unwrap();
        d
    }

    #[test]
    fn never_in_place_of_one_there() {
        let d = scratch("place");
        std::fs::write(d.join("notes.txt"), b"theirs").unwrap();
        std::fs::write(d.join("notes (2).txt"), b"theirs too").unwrap();
        let part = d.join(".zirah-remote-1.part");
        std::fs::write(&part, b"mine").unwrap();
        let to = place(&part, &d, "notes.txt").unwrap();
        assert_eq!(to, d.join("notes (3).txt"));
        assert_eq!(std::fs::read(&to).unwrap(), b"mine");
        assert_eq!(std::fs::read(d.join("notes.txt")).unwrap(), b"theirs");
        assert!(!part.exists(), "the part goes once it's in place");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[test]
    fn parts_are_new_and_private() {
        let d = scratch("part");
        let p = d.join("x.part");
        drop(private_file(&p).unwrap());
        assert!(private_file(&p).is_err(), "never one that's there");
        #[cfg(unix)]
        {
            use std::os::unix::fs::PermissionsExt;
            assert_eq!(std::fs::metadata(&p).unwrap().permissions().mode() & 0o777, 0o600);
        }
        let _ = std::fs::remove_dir_all(&d);
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn marked_as_from_elsewhere() {
        let d = scratch("mark");
        let p = d.join("f.txt");
        std::fs::write(&p, b"x").unwrap();
        mark(&p);
        let o = std::process::Command::new("/usr/bin/xattr").arg("-p").arg("com.apple.quarantine").arg(&p).output().unwrap();
        let v = String::from_utf8_lossy(&o.stdout);
        assert!(v.starts_with("0081;") && v.trim_end().ends_with(";Zirah Remote;"), "{v}");
        let _ = std::fs::remove_dir_all(&d);
    }

    /// A PDF of one page, made by hand (its offsets need not be right: PDFKit mends them)
    #[cfg(target_os = "macos")]
    fn a_pdf() -> Vec<u8> {
        b"%PDF-1.4\n1 0 obj<</Type/Catalog/Pages 2 0 R>>endobj\n2 0 obj<</Type/Pages/Kids[3 0 R]/Count 1>>endobj\n3 0 obj<</Type/Page/Parent 2 0 R/MediaBox[0 0 595 842]>>endobj\ntrailer<</Root 1 0 R>>\n%%EOF\n".to_vec()
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn a_print_operation_with_its_copies() {
        let d = scratch("pdf");
        let p = d.join("Quarterly report.pdf");
        std::fs::write(&p, a_pdf()).unwrap();
        unsafe {
            let (doc, op) = mac::prepare(&p, "Quarterly report", 3).expect("PDFKit reads it and makes the operation");
            assert_eq!(mac::copies_of(op), 3);
            mac::release(op);
            mac::release(doc);
        }
        std::fs::write(&p, b"not a pdf").unwrap();
        assert!(unsafe { mac::prepare(&p, "x", 1) }.is_none(), "no document, no operation");
        let _ = std::fs::remove_dir_all(&d);
    }
}
