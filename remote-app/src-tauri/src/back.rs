//! What the Zirah sends this computer, for work (desk "print" and "send";
//! src/remote/CONTRACT.md "Printing and files back"). One at a time (another
//! that comes meanwhile is answered "busy" and stopped), its number above the
//! last one's, and only in see and use:
//!
//!   - Pages printed there to "On <this computer>": a PDF of 256 MB at most,
//!     kept in this app's own cache folder (a day at most, 2 GB in all, the
//!     oldest going first), marked as from elsewhere and opened by nothing
//!     until the person says: a card "Pages from <Zirah>" with Print… and
//!     Dismiss, one at a time. Print… opens, on a Mac, the window's own print
//!     sheet (PDFKit), the copies asked for set (99 at most); on Windows and
//!     Linux the computer's PDF app, to print from there.
//!   - Files sent there (Files › Send to): into this computer's Downloads
//!     (made if it isn't there), under their own name made one this system
//!     takes, never in place of one already there ("name (2).txt"), marked as
//!     from elsewhere as the system marks downloads (a file that can't be
//!     marked isn't kept). As the person chose for that Zirah ("Files and
//!     pages from this Zirah", the board A13): Ask, the card asks first
//!     (Accept, Decline), every time, and none of it is read (nothing of it
//!     on this disk) until Accept; the Zirah waits carry::back::SEND_WAIT
//!     for it, the card a tenth less, so its word is in time; Always, straight in;
//!     Never, neither comes (print and send aren't offered it; one that comes
//!     anyway is refused). A change acts at once: Never stops what's coming
//!     and dismisses pages waiting, Always takes a file waiting for Accept.
//!
//! Neither is taken when this computer's disk would be left with less than
//! 1 GB and 2 % of it free (looked at again every 64 MB). Nothing it sends
//! names a folder here: the PDF's place is this app's own, a file's is
//! Downloads, and its name is only ever a name. The page hears:
//!
//!   incoming      {"n", "name", "size", "ask"}    a file starts coming (ask: Accept or Decline first)
//!   incomingGot   {"n", "got"}                    a few times a second
//!   incomingDone  {"n", "ok", "why"}              (why: room, big, short, stopped, error, mark, gone)
//!   printing      {"n", "title", "ok", "why"}     pages here, to print or dismiss; or why not
//!                                                 (why: busy, big, short, room, error, mark, gone)
use crate::store::Takes;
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
/// The most pages printed at once may be here (print jobs are rarely over 200 MB)
pub const MOST_PDF: u64 = 256 << 20;
/// What the printed pages kept here may take in all
const MOST_CACHE: u64 = 2 << 30;
/// Free space is looked at again after so much is written
const LOOK_AGAIN: u64 = 64 << 20;
/// How long a file waits for Accept, none of it read: a tenth less than the
/// Zirah waits (carry::back::SEND_WAIT, one number for both), so the word is in time
fn ask_wait() -> Duration {
    let w = carry::back::send_wait();
    w - w / 10
}

/// A file's or pages' bytes as they come (the line's Incoming; the tests' own)
trait Coming {
    async fn read(&mut self, buf: &mut [u8]) -> Result<Option<usize>, String>;
    fn stop(&mut self);
}

impl Coming for Incoming {
    async fn read(&mut self, buf: &mut [u8]) -> Result<Option<usize>, String> {
        Incoming::read(self, buf).await
    }
    fn stop(&mut self) {
        Incoming::stop(self)
    }
}
/// The most copies the print sheet starts with
pub const MOST_COPIES: u32 = 99;

/// What main.rs knows as one starts
pub struct Now {
    /// The connection may see and use
    pub can_use: bool,
    /// The Zirah's name (for the file's mark of where it came from)
    pub zirah: String,
}

/// One at a time, and numbers that only grow
#[derive(Default)]
struct Turn {
    busy: bool,
    last: u32,
}

impl Turn {
    /// n's turn, or why not: "busy" (one comes already), "error" (its number didn't grow)
    fn take(&mut self, n: u32) -> Result<(), &'static str> {
        if n <= self.last {
            return Err("error");
        }
        self.last = n;
        if self.busy {
            return Err("busy");
        }
        self.busy = true;
        Ok(())
    }
}

/// Pages here, waiting for Print… or Dismiss
struct Job {
    n: u32,
    title: String,
    copies: u32,
    pdf: PathBuf,
}

impl Job {
    /// Its folder, and the PDF in it, gone
    fn drop_pdf(&self) {
        if let Some(dir) = self.pdf.parent() {
            let _ = std::fs::remove_dir_all(dir);
        }
    }
}

#[derive(Default)]
pub struct Back {
    /// Files coming that the person stopped (or declined)
    stopped: Mutex<HashSet<u32>>,
    /// Files put in Downloads (for Show): only what this wrote
    placed: Mutex<HashMap<u32, PathBuf>>,
    turn: Mutex<Turn>,
    /// Files waiting for the person's Accept
    asking: Mutex<HashSet<u32>>,
    /// Accept or Decline pressed
    said: tokio::sync::Notify,
    /// The pages waiting for Print… or Dismiss (one at a time)
    waiting: Mutex<Option<Job>>,
    /// Files and pages from this Zirah, as the person chose (Ask until told)
    takes: Mutex<Option<Takes>>,
    /// The file coming now
    coming: Mutex<Option<u32>>,
    /// The Zirah's rules turned printing here off (for the rest of the connection)
    print_off: std::sync::atomic::AtomicBool,
}

fn msg(v: serde_json::Value) -> InvokeResponseBody {
    crate::json_msg(v)
}

/// Its turn, given back when this goes
struct Turned<'a>(&'a Mutex<Turn>);
impl Drop for Turned<'_> {
    fn drop(&mut self) {
        self.0.lock().unwrap().busy = false;
    }
}

impl Back {
    /// For a connection to a Zirah the person chose this for
    pub fn new(takes: Takes) -> Self {
        Back { takes: Mutex::new(Some(takes)), ..Default::default() }
    }

    pub fn takes(&self) -> Takes {
        self.takes.lock().unwrap().unwrap_or(Takes::Ask)
    }

    /// Anew for the same connection coming back: nothing of before (the
    /// Zirah's numbers start again), the person's choice as it is now
    pub fn afresh(&self) -> Self {
        Back::new(self.takes())
    }

    /// The person changed it while connected: at once. Never stops the file
    /// coming and dismisses the pages waiting (their number, for the card);
    /// Always takes a file waiting for Accept
    pub fn set_takes(&self, t: Takes) -> Option<u32> {
        *self.takes.lock().unwrap() = Some(t);
        match t {
            Takes::Never => {
                let coming = *self.coming.lock().unwrap();
                if let Some(n) = coming {
                    self.stop(n);
                }
                let job = self.waiting.lock().unwrap().take();
                job.map(|j| {
                    j.drop_pdf();
                    j.n
                })
            }
            Takes::Always => {
                self.asking.lock().unwrap().clear();
                self.said.notify_waiters();
                None
            }
            Takes::Ask => None,
        }
    }

    /// This file comes now, unless files from this Zirah are Never (marked
    /// coming before the choice is looked at: set_takes looks the other way
    /// round, so Never at the same moment still stops it)
    fn coming_now(&self, n: u32) -> bool {
        *self.coming.lock().unwrap() = Some(n);
        if self.takes() == Takes::Never {
            *self.coming.lock().unwrap() = None;
            return false;
        }
        true
    }

    /// The Zirah's rules turned printing here or Send to off mid-way (the
    /// board A13): the pages waiting for Print… go, and the file coming stops
    /// (the line drops the rest of its bytes as well)
    pub fn turned_off(&self, print: bool, send: bool) {
        if print {
            self.print_off.store(true, std::sync::atomic::Ordering::SeqCst);
            let job = self.waiting.lock().unwrap().take();
            if let Some(j) = job {
                j.drop_pdf();
            }
        }
        if send {
            let coming = *self.coming.lock().unwrap();
            if let Some(n) = coming {
                self.stop(n);
            }
        }
    }

    /// Pages coming are refused now, and why (Never: "stopped"; printing
    /// here turned off on the Zirah: "off"), or None
    fn pages_refused(&self) -> Option<&'static str> {
        if self.takes() == Takes::Never {
            Some("stopped")
        } else if self.print_off.load(std::sync::atomic::Ordering::SeqCst) {
            Some("off")
        } else {
            None
        }
    }

    /// Pages spooled whole: kept for Print… unless refused since (looked at
    /// with the card's one place held: set_takes sets the choice first, then
    /// takes what's there, so Never at the same moment still drops them)
    fn keep_pages(&self, job: Job) -> Result<(), &'static str> {
        let mut w = self.waiting.lock().unwrap();
        if let Some(why) = self.pages_refused() {
            drop(w);
            job.drop_pdf();
            return Err(why);
        }
        *w = Some(job);
        Ok(())
    }

    fn turn(&self, n: u32) -> Result<Turned<'_>, &'static str> {
        self.turn.lock().unwrap().take(n)?;
        Ok(Turned(&self.turn))
    }

    /// Stop (or Decline) a file coming
    pub fn stop(&self, n: u32) {
        {
            let mut s = self.stopped.lock().unwrap();
            if s.len() < 64 {
                s.insert(n);
            }
        }
        self.said.notify_waiters();
    }

    /// Accept a file the card asked about
    pub fn accept(&self, n: u32) {
        self.asking.lock().unwrap().remove(&n);
        self.said.notify_waiters();
    }

    /// Where file `n` went, when it went there
    pub fn placed(&self, n: u32) -> Option<PathBuf> {
        self.placed.lock().unwrap().get(&n).cloned()
    }

    /// The connection ended: pages not printed go
    pub fn end(&self) {
        if let Some(job) = self.waiting.lock().unwrap().take() {
            job.drop_pdf();
        }
        let asked: Vec<u32> = self.asking.lock().unwrap().drain().collect();
        for n in asked {
            self.stop(n);
        }
    }

    /// Pages printed on the Zirah: kept here, marked, for the card to print
    #[allow(clippy::too_many_arguments)]
    pub async fn print(self: Arc<Self>, app: AppHandle, session: Arc<Session>, events: Channel<InvokeResponseBody>, now: Now, n: u32, title: String, copies: u32, mut from: Incoming) {
        let (ok, why) = match self.turn(n) {
            Err(why) => {
                from.stop();
                (false, why)
            }
            Ok(_turn) => {
                if !now.can_use {
                    from.stop();
                    (false, "off")
                } else if self.takes() == Takes::Never {
                    // (none from this Zirah, as the person chose: the Zirah says they were stopped here)
                    from.stop();
                    (false, "stopped")
                } else if self.waiting.lock().unwrap().is_some() {
                    // (one waits already: it's printed or dismissed first)
                    from.stop();
                    (false, "busy")
                } else {
                    // (Never, or printing turned off, while they come: they stop, and
                    // pages spooled whole meanwhile aren't kept; the review's L1)
                    let spooled = match app.path().app_cache_dir() {
                        Ok(cache) => spool(&cache.join("print"), n, &now.zirah, &mut from, &|| self.pages_refused()).await,
                        Err(_) => {
                            from.stop();
                            Err("error")
                        }
                    };
                    match spooled.and_then(|pdf| self.keep_pages(Job { n, title: title.clone(), copies: copies_here(copies), pdf })) {
                        Ok(()) => (true, ""),
                        Err(why) => (false, why),
                    }
                }
            }
        };
        let _ = session.got(kind::PRINT_GOT, n, ok, why).await;
        if why != "off" {
            let _ = events.send(msg(json!({"type": "printing", "n": n, "title": title, "ok": ok, "why": why})));
        }
    }

    /// Print… on the card: this computer's print window with the pages, or
    /// why not ("busy": a print sheet is open; the card stays)
    pub async fn print_now(&self, app: &AppHandle, n: u32) -> Result<(), &'static str> {
        let job = {
            let mut w = self.waiting.lock().unwrap();
            match w.take() {
                Some(j) if j.n == n => j,
                other => {
                    *w = other;
                    return Err("gone");
                }
            }
        };
        match show(app, job.pdf.clone(), &job.title, job.copies).await {
            (true, _) => Ok(()),
            (false, "busy") => {
                let mut w = self.waiting.lock().unwrap();
                if w.is_none() {
                    *w = Some(job);
                } else {
                    job.drop_pdf();
                }
                Err("busy")
            }
            (false, why) => {
                // (it didn't open: it isn't kept)
                job.drop_pdf();
                Err(why)
            }
        }
    }

    /// Dismiss on the card: the pages go
    pub fn dismiss(&self, n: u32) {
        let mut w = self.waiting.lock().unwrap();
        if w.as_ref().is_some_and(|j| j.n == n) {
            if let Some(j) = w.take() {
                j.drop_pdf();
            }
        }
    }

    /// A file sent from the Zirah: into Downloads
    pub async fn receive(self: Arc<Self>, session: Arc<Session>, events: Channel<InvokeResponseBody>, now: Now, n: u32, name: String, size: u64, mut from: Incoming) {
        let (ok, why) = match self.turn(n) {
            Err(why) => {
                from.stop();
                (false, why)
            }
            Ok(_turn) if !now.can_use => {
                from.stop();
                (false, "off")
            }
            Ok(_turn) if !self.coming_now(n) => {
                // (none from this Zirah, as the person chose)
                from.stop();
                (false, "stopped")
            }
            Ok(_turn) => {
                let here = here_name(&name);
                // (Ask: every file waits for Accept, even while the window is in use)
                let ask = self.takes() == Takes::Ask;
                if ask {
                    self.asking.lock().unwrap().insert(n);
                }
                let _ = events.send(msg(json!({"type": "incoming", "n": n, "name": here, "size": size, "ask": ask})));
                let told = |got: u64| {
                    let _ = events.send(msg(json!({"type": "incomingGot", "n": n, "got": got})));
                };
                let r = match crate::update::downloads() {
                    Some(dir) => self.take(n, &dir, &here, size, &now.zirah, &mut from, &told).await,
                    None => {
                        from.stop();
                        Err("error")
                    }
                };
                *self.coming.lock().unwrap() = None;
                self.asking.lock().unwrap().remove(&n);
                self.stopped.lock().unwrap().remove(&n);
                let (ok, why) = match r {
                    Ok(path) => {
                        self.placed.lock().unwrap().insert(n, path);
                        (true, "")
                    }
                    Err(why) => (false, why),
                };
                let _ = events.send(msg(json!({"type": "incomingDone", "n": n, "ok": ok, "why": why})));
                (ok, why)
            }
        };
        let _ = session.got(kind::SEND_GOT, n, ok, why).await;
    }

    /// File n into `dir` as `here`: Asked, none of it is read, and nothing of
    /// it is on this disk, until Accept (Decline, or nothing for ask_wait():
    /// it's stopped); then read into a .part only this app names
    /// (.zirah-remote-<n>-<stamp>.part), and that put in place
    #[allow(clippy::too_many_arguments)]
    async fn take<C: Coming>(&self, n: u32, dir: &Path, here: &str, size: u64, zirah: &str, from: &mut C, told: &(dyn Fn(u64) + Send + Sync)) -> Result<PathBuf, &'static str> {
        // (all of it, with this computer's own share kept free)
        if !room(dir, size) {
            from.stop();
            return Err("room");
        }
        if !self.accepted(n).await {
            from.stop();
            return Err("stopped");
        }
        // (the disk may have filled while it waited)
        if !room(dir, size) {
            from.stop();
            return Err("room");
        }
        let dir = dir.to_path_buf();
        let stamp = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
        let part = dir.join(format!(".zirah-remote-{n}-{stamp}.part"));
        let mut file = match private_file(&part) {
            Ok(f) => f,
            Err(e) => {
                from.stop();
                return Err(if full(&e) { "room" } else { "error" });
            }
        };
        let mut got = 0u64;
        let mut looked = 0u64;
        let mut said = Instant::now();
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
            if got - looked >= LOOK_AGAIN {
                looked = got;
                if !room(&dir, size - got) {
                    from.stop();
                    return failed("room", &part);
                }
            }
            if let Err(e) = file.write_all(&buf[..k]) {
                from.stop();
                return failed(if full(&e) { "room" } else { "error" }, &part);
            }
            if said.elapsed() >= Duration::from_millis(250) {
                said = Instant::now();
                told(got);
            }
        }
        if got < size {
            return failed("short", &part);
        }
        if let Err(e) = file.sync_all() {
            return failed(if full(&e) { "room" } else { "error" }, &part);
        }
        drop(file);
        // (stopped as its last piece came: it goes)
        if self.stopped.lock().unwrap().contains(&n) {
            return failed("stopped", &part);
        }
        // (marked before it has its name: the name never shows a file without it)
        if !mark(&part, zirah) {
            return failed("mark", &part);
        }
        match place(&part, &dir, here, zirah) {
            Ok(placed) => Ok(placed),
            Err(why) => failed(why, &part),
        }
    }

    /// The person's word on file n: true once accepted (or never asked)
    async fn accepted(&self, n: u32) -> bool {
        let until = tokio::time::Instant::now() + ask_wait();
        loop {
            // (made before looking: a word said meanwhile still wakes it)
            let said = self.said.notified();
            if self.stopped.lock().unwrap().contains(&n) {
                return false;
            }
            if !self.asking.lock().unwrap().contains(&n) {
                return true;
            }
            if tokio::time::timeout_at(until, said).await.is_err() {
                return false;
            }
        }
    }
}

/// A name only take() makes: .zirah-remote-<n>-<stamp>.part, both numbers
fn ours(name: &str) -> bool {
    let Some(mid) = name.strip_prefix(".zirah-remote-").and_then(|m| m.strip_suffix(".part")) else { return false };
    let mut nums = mid.split('-');
    let number = |p: Option<&str>| p.is_some_and(|p| !p.is_empty() && p.len() <= 40 && p.bytes().all(|b| b.is_ascii_digit()));
    number(nums.next()) && number(nums.next()) && nums.next().is_none()
}

/// What a crash left in `dir` of files coming (the review's L3): only files
/// with a name this app makes (ours), not written to for `quiet` (one coming
/// is written to all the time; one waiting for Accept has no .part), the
/// person's own (owned_by), never a folder or a link. How many went
pub fn sweep_parts(dir: &Path, quiet: Duration) -> usize {
    let Ok(list) = std::fs::read_dir(dir) else { return 0 };
    let now = SystemTime::now();
    let mut gone = 0;
    for e in list.flatten().take(100_000) {
        let name = e.file_name();
        if !name.to_str().is_some_and(ours) {
            continue;
        }
        let Ok(m) = std::fs::symlink_metadata(e.path()) else { continue };
        let old = m.modified().ok().and_then(|t| now.duration_since(t).ok()).is_some_and(|age| age >= quiet);
        if m.file_type().is_file() && old && owned_by(&m, person()) && std::fs::remove_file(e.path()).is_ok() {
            gone += 1;
        }
    }
    gone
}

/// Whose a file is: on Linux and macOS, its owner's number; Windows keeps a
/// person's Downloads their own, so there every one is theirs
#[cfg(unix)]
fn owned_by(m: &std::fs::Metadata, uid: u32) -> bool {
    use std::os::unix::fs::MetadataExt;
    m.uid() == uid
}
#[cfg(not(unix))]
fn owned_by(_: &std::fs::Metadata, _: u32) -> bool {
    true
}

/// The person this app runs as (their number; 0 on Windows, where owned_by
/// doesn't look)
fn person() -> u32 {
    #[cfg(unix)]
    return unsafe { libc::getuid() };
    #[cfg(not(unix))]
    return 0;
}

/// At start: sweep_parts in Downloads, if it's there (never made for this)
pub fn sweep_downloads() {
    let Some(home) = std::env::var_os(if cfg!(windows) { "USERPROFILE" } else { "HOME" }).map(PathBuf::from) else { return };
    let dir = home.join("Downloads");
    if home.is_absolute() && dir.is_dir() {
        sweep_parts(&dir, Duration::from_secs(3600));
    }
}

/// The copies the print sheet starts with: those asked for, 1 to 99
pub fn copies_here(copies: u32) -> u32 {
    copies.clamp(1, MOST_COPIES)
}

/// A full disk (or the person's share of it)
fn full(e: &std::io::Error) -> bool {
    matches!(e.kind(), ErrorKind::StorageFull | ErrorKind::QuotaExceeded)
}

/// `more` bytes fit, with this computer's own share kept free: 1 GB and 2 %
/// of the disk, as the Zirah keeps for what comes to it
pub fn fits(more: u64, free: u64, total: u64) -> bool {
    let keep = (1u64 << 30).max(total / 50);
    more <= free.saturating_sub(keep)
}

/// Room for `more` bytes on `dir`'s disk (when the system says what's free)
fn room(dir: &Path, more: u64) -> bool {
    space(dir).is_none_or(|(free, total)| fits(more, free, total))
}

/// What's free on `dir`'s disk for this person, and its size
#[cfg(target_os = "macos")]
fn space(dir: &Path) -> Option<(u64, u64)> {
    use std::os::unix::ffi::OsStrExt;
    // struct statfs with 64-bit inodes (2168 bytes): its first fields, and room for the rest
    #[repr(C)]
    struct StatFs {
        bsize: u32,
        iosize: i32,
        blocks: u64,
        bfree: u64,
        bavail: u64,
        rest: [u8; 4096],
    }
    extern "C" {
        #[cfg_attr(target_arch = "x86_64", link_name = "statfs$INODE64")]
        fn statfs(path: *const std::ffi::c_char, buf: *mut StatFs) -> i32;
    }
    let p = std::ffi::CString::new(dir.as_os_str().as_bytes()).ok()?;
    let mut s = StatFs { bsize: 0, iosize: 0, blocks: 0, bfree: 0, bavail: 0, rest: [0; 4096] };
    // SAFETY: a path and a buffer bigger than the struct the system fills
    if unsafe { statfs(p.as_ptr(), &mut s) } != 0 || s.bsize == 0 {
        return None;
    }
    Some((s.bavail.saturating_mul(s.bsize as u64), s.blocks.saturating_mul(s.bsize as u64)))
}

#[cfg(all(target_os = "linux", target_pointer_width = "64"))]
fn space(dir: &Path) -> Option<(u64, u64)> {
    use std::os::unix::ffi::OsStrExt;
    // struct statvfs on 64-bit Linux (glibc and musl): its first fields, and room for the rest
    #[repr(C)]
    struct StatVfs {
        bsize: u64,
        frsize: u64,
        blocks: u64,
        bfree: u64,
        bavail: u64,
        rest: [u8; 512],
    }
    extern "C" {
        fn statvfs(path: *const std::ffi::c_char, buf: *mut StatVfs) -> i32;
    }
    let p = std::ffi::CString::new(dir.as_os_str().as_bytes()).ok()?;
    let mut s = StatVfs { bsize: 0, frsize: 0, blocks: 0, bfree: 0, bavail: 0, rest: [0; 512] };
    // SAFETY: a path and a buffer bigger than the struct the system fills
    if unsafe { statvfs(p.as_ptr(), &mut s) } != 0 {
        return None;
    }
    let unit = if s.frsize > 0 { s.frsize } else { s.bsize };
    Some((s.bavail.saturating_mul(unit), s.blocks.saturating_mul(unit)))
}

#[cfg(windows)]
fn space(dir: &Path) -> Option<(u64, u64)> {
    use std::os::windows::ffi::OsStrExt;
    #[link(name = "kernel32")]
    extern "system" {
        fn GetDiskFreeSpaceExW(dir: *const u16, avail: *mut u64, total: *mut u64, free: *mut u64) -> i32;
    }
    let w: Vec<u16> = dir.as_os_str().encode_wide().chain(Some(0)).collect();
    let (mut avail, mut total, mut free) = (0u64, 0u64, 0u64);
    // SAFETY: a NUL-ended wide path and three ULARGE_INTEGERs
    (unsafe { GetDiskFreeSpaceExW(w.as_ptr(), &mut avail, &mut total, &mut free) } != 0).then_some((avail, total))
}

#[cfg(not(any(target_os = "macos", all(target_os = "linux", target_pointer_width = "64"), windows)))]
fn space(_: &Path) -> Option<(u64, u64)> {
    None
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
/// folder, no control characters); this also leaves out what doesn't show
/// (format characters, Hangul fillers; a run of spaces is one), what Windows
/// reads as a stream or a device (a "name:stream" would put it somewhere
/// else), and a leading dot (it would be hidden). On Windows a file its shell
/// reads by itself (shortcuts, library and search places, themes) comes as
/// text: "name.url.txt"
pub fn here_name(name: &str) -> String {
    let plain = shown(&carry::plain_name(name));
    let mut s: String = plain.chars().map(|c| if "<>:\"|?*".contains(c) { '_' } else { c }).collect();
    s = s.trim_start_matches(['.', ' ']).trim_end_matches(['.', ' ']).to_string();
    let stem = s.split('.').next().unwrap_or("").trim_end().to_uppercase();
    let numbered = |p: &str| stem.strip_prefix(p).is_some_and(|d| matches!(d, "0" | "1" | "2" | "3" | "4" | "5" | "6" | "7" | "8" | "9" | "¹" | "²" | "³"));
    let device = matches!(stem.as_str(), "CON" | "PRN" | "AUX" | "NUL" | "CONIN$" | "CONOUT$") || numbered("COM") || numbered("LPT");
    if device {
        s.insert(0, '_');
    }
    if s.is_empty() {
        s = "file".into();
    }
    if cfg!(windows) && shell_reads(&s) {
        s = as_text(&s);
    }
    s
}

/// What Windows' shell reads by itself when it shows a folder or opens one
/// (where an icon or a place is, which may be another computer's share)
pub fn shell_reads(name: &str) -> bool {
    const KINDS: &[&str] = &[".url", ".lnk", ".scf", ".library-ms", ".searchconnector-ms", ".settingcontent-ms", ".appref-ms", ".theme", ".themepack", ".desktop"];
    let n = name.to_lowercase();
    n == "desktop.ini" || KINDS.iter().any(|k| n.ends_with(k))
}

/// "name.url" as "name.url.txt", still 255 bytes at most
pub fn as_text(name: &str) -> String {
    let ext = name.rfind('.').map(|i| &name[i..]).filter(|e| e.len() <= 32).unwrap_or("");
    let mut base = name[..name.len() - ext.len()].to_string();
    while base.len() + ext.len() + 4 > carry::MOST_NAME {
        base.pop();
    }
    format!("{base}{ext}.txt")
}

/// A name as it shows: format characters out (zero-width spaces, soft
/// hyphens, tags…; the joiners stay between letters, as Urdu, Persian and
/// emoji need them), the Hangul fillers out, and any run of spaces one space
pub fn shown(name: &str) -> String {
    let cs: Vec<char> = name.chars().collect();
    let mut out = String::with_capacity(name.len());
    let mut space = false;
    for (i, &c) in cs.iter().enumerate() {
        if c.is_whitespace() {
            space = true;
            continue;
        }
        if matches!(c, '\u{200C}' | '\u{200D}') {
            let before = i.checked_sub(1).map(|j| cs[j]);
            let after = cs.get(i + 1).copied();
            if !(before.is_some_and(|b| joins(b, c)) && after.is_some_and(|a| joins(a, c))) {
                continue;
            }
        } else if format_char(c) || matches!(c, '\u{3164}' | '\u{115F}') {
            continue;
        }
        if std::mem::take(&mut space) {
            out.push(' ');
        }
        out.push(c);
    }
    out
}

/// A letter a joiner may stand by (and for ZWJ, an emoji's parts)
fn joins(c: char, joiner: char) -> bool {
    c.is_alphabetic() || (joiner == '\u{200D}' && matches!(c as u32, 0x1F000..=0x1FAFF | 0x2600..=0x27BF | 0x2B00..=0x2BFF | 0xFE0F))
}

/// Unicode's format characters (General Category Cf)
fn format_char(c: char) -> bool {
    matches!(c as u32,
        0x00AD | 0x0600..=0x0605 | 0x061C | 0x06DD | 0x070F | 0x0890..=0x0891 | 0x08E2 | 0x180E
        | 0x200B..=0x200F | 0x202A..=0x202E | 0x2060..=0x2064 | 0x2066..=0x206F | 0xFEFF | 0xFFF9..=0xFFFB
        | 0x110BD | 0x110CD | 0x13430..=0x1343F | 0x1BCA0..=0x1BCA3 | 0x1D173..=0x1D17A | 0xE0001 | 0xE0020..=0xE007F)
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
/// copy into a new file instead (marked before anything's in it): a rename
/// could replace one
fn place(part: &Path, dir: &Path, here: &str, zirah: &str) -> Result<PathBuf, &'static str> {
    let mut links = true;
    for i in 1..=999 {
        let to = dir.join(numbered(here, i));
        if links {
            match std::fs::hard_link(part, &to) {
                Ok(()) => {
                    let _ = std::fs::remove_file(part);
                    return Ok(to);
                }
                Err(e) if e.kind() == ErrorKind::AlreadyExists => continue,
                Err(_) => links = false,
            }
        }
        let mut new = match private_file(&to) {
            Ok(f) => f,
            Err(e) if e.kind() == ErrorKind::AlreadyExists => continue,
            Err(_) => return Err("error"),
        };
        if !mark(&to, zirah) {
            drop(new);
            let _ = std::fs::remove_file(&to);
            return Err("mark");
        }
        let copied = std::fs::File::open(part).and_then(|mut from| std::io::copy(&mut from, &mut new)).and_then(|_| new.sync_all());
        drop(new);
        if copied.is_err() {
            let _ = std::fs::remove_file(&to);
            return Err("error");
        }
        let _ = std::fs::remove_file(part);
        return Ok(to);
    }
    Err("error")
}

/// Where a file came from, as Linux's browsers say it (user.xdg.origin.url)
#[cfg_attr(not(target_os = "linux"), allow(dead_code))]
pub fn origin_url(zirah: &str) -> String {
    let mut u = String::from("zirah-remote://");
    for b in zirah.bytes() {
        if b.is_ascii_alphanumeric() || b"-._~".contains(&b) {
            u.push(b as char);
        } else {
            u.push_str(&format!("%{b:02X}"));
        }
    }
    u.push('/');
    u
}

/// From elsewhere, as the system marks downloads: on a Mac quarantined (it
/// asks before an app from it first opens), on Windows of the internet's
/// zone. False when it couldn't be marked (the file isn't kept then). Linux
/// has no such mark: where the file system takes it, the Zirah it came from
/// (user.xdg.origin.url), and a file is kept without it
fn mark(path: &Path, zirah: &str) -> bool {
    #[cfg(target_os = "macos")]
    {
        use std::os::unix::ffi::OsStrExt;
        let _ = zirah;
        extern "C" {
            fn setxattr(path: *const std::ffi::c_char, name: *const std::ffi::c_char, value: *const std::ffi::c_void, size: usize, position: u32, options: i32) -> i32;
        }
        let secs = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_secs()).unwrap_or(0);
        let value = format!("0081;{secs:08x};Zirah Remote;");
        let Ok(p) = std::ffi::CString::new(path.as_os_str().as_bytes()) else { return false };
        // XATTR_NOFOLLOW: the file itself
        unsafe { setxattr(p.as_ptr(), c"com.apple.quarantine".as_ptr(), value.as_ptr().cast(), value.len(), 0, 1) == 0 }
    }
    #[cfg(windows)]
    {
        let _ = zirah;
        let mut stream = path.as_os_str().to_os_string();
        stream.push(":Zone.Identifier");
        std::fs::write(PathBuf::from(stream), b"[ZoneTransfer]\r\nZoneId=3\r\n").is_ok()
    }
    #[cfg(target_os = "linux")]
    {
        use std::os::unix::ffi::OsStrExt;
        extern "C" {
            fn lsetxattr(path: *const std::ffi::c_char, name: *const std::ffi::c_char, value: *const std::ffi::c_void, size: usize, flags: i32) -> i32;
        }
        let url = origin_url(zirah);
        if let Ok(p) = std::ffi::CString::new(path.as_os_str().as_bytes()) {
            // SAFETY: a path, a name and a value with its length
            let _ = unsafe { lsetxattr(p.as_ptr(), c"user.xdg.origin.url".as_ptr(), url.as_ptr().cast(), url.len(), 0) };
        }
        true
    }
    #[cfg(not(any(target_os = "macos", windows, target_os = "linux")))]
    {
        let _ = (path, zirah);
        true
    }
}

/// The PDF, whole, in this app's own folder for it (old ones swept, and the
/// oldest gone while there'd be more than 2 GB), marked as from elsewhere;
/// its name only "print-<n>.pdf" (the job's title is for the card)
async fn spool<C: Coming>(dir: &Path, n: u32, zirah: &str, from: &mut C, refused: &(dyn Fn() -> Option<&'static str> + Send + Sync)) -> Result<PathBuf, &'static str> {
    let dir = dir.to_path_buf();
    tidy(&dir, KEEP, MOST_CACHE, MOST_PDF);
    let stamp = SystemTime::now().duration_since(SystemTime::UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
    let one = dir.join(format!("{n}-{stamp}"));
    let made = std::fs::create_dir_all(&one).and_then(|()| private_dir(&dir)).and_then(|()| private_dir(&one));
    if made.is_err() {
        from.stop();
        return Err("error");
    }
    let gone = |why: &'static str| {
        let _ = std::fs::remove_dir_all(&one);
        Err(why)
    };
    if !room(&one, LOOK_AGAIN) {
        from.stop();
        return gone("room");
    }
    let path = one.join(format!("print-{n}.pdf"));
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
    let mut looked = 0u64;
    loop {
        if let Some(why) = refused() {
            from.stop();
            return gone(why);
        }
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
        if got > MOST_PDF {
            from.stop();
            return gone("big");
        }
        if got - looked >= LOOK_AGAIN {
            looked = got;
            if !room(&one, LOOK_AGAIN) {
                from.stop();
                return gone("room");
            }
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
    drop(file);
    if !mark(&path, zirah) {
        return gone("mark");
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

/// The printed pages kept here: those older than `keep` go, then the oldest
/// while what's left and `next` (the one coming) would be more than `most`
fn tidy(dir: &Path, keep: Duration, most: u64, next: u64) {
    let Ok(list) = std::fs::read_dir(dir) else { return };
    let mut jobs: Vec<(SystemTime, u64, PathBuf)> = Vec::new();
    for e in list.flatten().take(1000) {
        if !e.file_type().is_ok_and(|t| t.is_dir() && !t.is_symlink()) {
            continue;
        }
        let Ok(when) = e.metadata().and_then(|m| m.modified()) else { continue };
        if when.elapsed().is_ok_and(|age| age > keep) {
            let _ = std::fs::remove_dir_all(e.path());
            continue;
        }
        let size = std::fs::read_dir(e.path())
            .map(|l| l.flatten().take(16).filter_map(|f| f.metadata().ok()).filter(|m| m.is_file()).map(|m| m.len()).sum())
            .unwrap_or(0);
        jobs.push((when, size, e.path()));
    }
    jobs.sort();
    let mut all: u64 = jobs.iter().map(|j| j.1).sum();
    for (_, size, path) in jobs {
        if all.saturating_add(next) <= most {
            break;
        }
        if std::fs::remove_dir_all(&path).is_ok() {
            all -= size;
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
            let _ = tx.send(mac::print(win, &pdf, &title, copies_here(copies)));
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
        #[cfg(windows)]
        let opened = {
            // (in quotes: Explorer reads commas in what it's given as its own)
            use std::os::windows::process::CommandExt;
            let mut quoted = std::ffi::OsString::from("\"");
            quoted.push(pdf.as_os_str());
            quoted.push("\"");
            std::process::Command::new("explorer").raw_arg(quoted).spawn()
        };
        #[cfg(not(windows))]
        let opened = std::process::Command::new("xdg-open").arg(&pdf).spawn();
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
    fn ask_always_never() {
        // Ask: it comes, and waits for Accept
        let b = Back::new(Takes::Ask);
        assert!(b.coming_now(1));
        b.asking.lock().unwrap().insert(1);
        // Always now: the one waiting for Accept is taken
        assert_eq!(b.set_takes(Takes::Always), None);
        assert!(b.asking.lock().unwrap().is_empty());
        // Never now: the one coming is stopped, pages waiting go
        let dir = std::env::temp_dir().join(format!("zirah-remote-test-{}-never", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("pages.pdf"), b"%PDF").unwrap();
        *b.waiting.lock().unwrap() = Some(Job { n: 7, title: "Report".into(), copies: 1, pdf: dir.join("pages.pdf") });
        assert_eq!(b.set_takes(Takes::Never), Some(7));
        assert!(b.stopped.lock().unwrap().contains(&1));
        assert!(b.waiting.lock().unwrap().is_none() && !dir.exists());
        // and the next one doesn't come
        assert!(!b.coming_now(2));
        assert_eq!(*b.coming.lock().unwrap(), None);
        // None chosen: Ask
        assert_eq!(Back::default().takes(), Takes::Ask);
        // The Zirah's rules mid-way: pages waiting go, the file coming stops
        let b = Back::new(Takes::Always);
        assert!(b.coming_now(3));
        std::fs::create_dir_all(&dir).unwrap();
        std::fs::write(dir.join("pages.pdf"), b"%PDF").unwrap();
        *b.waiting.lock().unwrap() = Some(Job { n: 8, title: String::new(), copies: 1, pdf: dir.join("pages.pdf") });
        b.turned_off(true, false);
        assert!(b.waiting.lock().unwrap().is_none() && !dir.exists() && b.stopped.lock().unwrap().is_empty());
        b.turned_off(false, true);
        assert!(b.stopped.lock().unwrap().contains(&3));
    }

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
    fn names_as_they_show() {
        // A run of spaces is one ("report.pdf" and forty spaces before ".exe")
        assert_eq!(here_name(&format!("report.pdf{}.exe", " ".repeat(40))), "report.pdf .exe");
        assert_eq!(here_name("a\u{00A0}\u{2003} b.txt"), "a b.txt");
        assert_eq!(here_name("  . hidden.txt"), "hidden.txt");
        // What doesn't show goes: zero-width spaces, soft hyphens, tags, Hangul fillers
        assert_eq!(here_name("report.pdf\u{200B}.exe"), "report.pdf.exe");
        assert_eq!(here_name("in\u{00AD}voice\u{2060}.pdf"), "invoice.pdf");
        assert_eq!(here_name("x\u{E0041}\u{FEFF}y.txt"), "xy.txt");
        assert_eq!(here_name("\u{3164}\u{115F}.txt"), "txt");
        assert_eq!(here_name("\u{200B}\u{200B}"), "file");
        // Joiners stay between letters (Persian, Urdu) and in emoji, nowhere else
        assert_eq!(here_name("\u{645}\u{6CC}\u{200C}\u{6BA}.txt"), "\u{645}\u{6CC}\u{200C}\u{6BA}.txt");
        assert_eq!(here_name("👨\u{200D}👩\u{200D}👧.png"), "👨\u{200D}👩\u{200D}👧.png");
        assert_eq!(here_name("report.pdf\u{200D}.exe"), "report.pdf.exe");
        assert_eq!(here_name("\u{200C}a.txt"), "a.txt");
        assert_eq!(here_name("a\u{200C}👧.txt"), "a👧.txt", "ZWNJ only between letters");
    }

    #[test]
    fn what_windows_shell_reads_comes_as_text() {
        for n in ["Meeting.url", "x.LNK", "a.scf", "Docs.library-ms", "s.searchConnector-ms", "s.SettingContent-ms", "a.appref-ms", "dark.theme", "dark.themepack", "app.desktop", "desktop.ini", "Desktop.INI"] {
            assert!(shell_reads(n), "{n}");
        }
        for n in ["notes.txt", "Meeting.url.txt", "desktop.ini.bak", "my desktop.ini", "theme.pdf", "urls"] {
            assert!(!shell_reads(n), "{n}");
        }
        assert_eq!(as_text("Meeting.url"), "Meeting.url.txt");
        assert_eq!(as_text("desktop.ini"), "desktop.ini.txt");
        let long = format!("{}.url", "é".repeat(125));
        let t = as_text(&long);
        assert!(t.len() <= carry::MOST_NAME && t.ends_with(".url.txt") && t.starts_with('é'), "{t}");
    }

    #[test]
    fn free_space_kept() {
        const G: u64 = 1 << 30;
        // 1 GB kept on a small disk, 2 % on a big one
        assert!(fits(G, 2 * G, 20 * G));
        assert!(!fits(G + 1, 2 * G, 20 * G));
        assert!(fits(0, G, 10 * G));
        assert!(!fits(1, G, 10 * G));
        assert!(fits(10 * G, 30 * G, 1000 * G));
        assert!(!fits(10 * G + 1, 30 * G, 1000 * G), "20 GB of 1 TB kept");
        assert!(!fits(1, 0, 0));
    }

    #[cfg(any(target_os = "macos", target_os = "linux", windows))]
    #[test]
    fn free_space_of_this_disk() {
        let (free, total) = space(&std::env::temp_dir()).expect("the system says");
        assert!(total > 1 << 30 && free <= total, "{free} of {total}");
    }

    #[test]
    fn one_at_a_time_and_numbers_grow() {
        let mut t = Turn::default();
        assert_eq!(t.take(1), Ok(()));
        assert_eq!(t.take(2), Err("busy"), "one comes already");
        t.busy = false;
        assert_eq!(t.take(2), Err("error"), "seen once");
        assert_eq!(t.take(1), Err("error"));
        assert_eq!(t.take(5), Ok(()));
        let b = Back::default();
        {
            let _turn = b.turn(9).unwrap();
            assert!(matches!(b.turn(10), Err("busy")));
        }
        assert!(b.turn(11).is_ok(), "given back when it's over");
    }

    #[test]
    fn copies_the_sheet_starts_with() {
        assert_eq!(copies_here(0), 1);
        assert_eq!(copies_here(1), 1);
        assert_eq!(copies_here(3), 3);
        assert_eq!(copies_here(99), 99);
        assert_eq!(copies_here(999), 99);
    }

    #[test]
    fn where_it_came_from() {
        assert_eq!(origin_url("Office PC"), "zirah-remote://Office%20PC/");
        assert_eq!(origin_url("Alex’s/Zirah?"), "zirah-remote://Alex%E2%80%99s%2FZirah%3F/");
    }

    /// A file's bytes, as the line would give them, counted
    struct Source {
        data: Vec<u8>,
        at: usize,
        reads: Arc<std::sync::atomic::AtomicUsize>,
        stopped: Arc<std::sync::atomic::AtomicBool>,
    }
    impl Source {
        fn new(data: Vec<u8>) -> Self {
            Source { data, at: 0, reads: Default::default(), stopped: Default::default() }
        }
    }
    impl Coming for Source {
        async fn read(&mut self, buf: &mut [u8]) -> Result<Option<usize>, String> {
            use std::sync::atomic::Ordering::SeqCst;
            if self.stopped.load(SeqCst) {
                return Err("stopped".into());
            }
            self.reads.fetch_add(1, SeqCst);
            let k = buf.len().min(self.data.len() - self.at);
            if k == 0 {
                return Ok(None);
            }
            buf[..k].copy_from_slice(&self.data[self.at..self.at + k]);
            self.at += k;
            Ok(Some(k))
        }
        fn stop(&mut self) {
            self.stopped.store(true, std::sync::atomic::Ordering::SeqCst);
        }
    }

    fn files_in(dir: &Path) -> Vec<String> {
        let mut v: Vec<String> = std::fs::read_dir(dir).unwrap().flatten().map(|e| e.file_name().to_string_lossy().into_owned()).collect();
        v.sort();
        v
    }

    // Ask reads none of a file, and puts nothing of it on this disk, until
    // Accept (the review's L3, the coordinator's A); on a clock 60 times
    // shorter (the Zirah's wait 10 s, the card's 9 s)
    #[tokio::test(flavor = "multi_thread", worker_threads = 2)]
    async fn ask_reads_nothing_until_accept() {
        use std::sync::atomic::Ordering::SeqCst;
        carry::back::shorter_clock(60);
        assert_eq!(ask_wait(), Duration::from_secs(9));
        let dir = std::env::temp_dir().join(format!("zirah-remote-test-{}-ask", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let data: Vec<u8> = (0..3u32 << 20).map(|i| (i % 251) as u8).collect();
        let none = |_: u64| {};

        // Accepted after 3 "minutes": nothing read or kept until then, then all of it
        let b = Arc::new(Back::new(Takes::Ask));
        b.asking.lock().unwrap().insert(1);
        let src = Source::new(data.clone());
        let reads = src.reads.clone();
        let t = tokio::spawn({
            let (b, dir) = (b.clone(), dir.clone());
            async move {
                let mut src = src;
                b.take(1, &dir, "report.bin", 3 << 20, "Office PC", &mut src, &none).await
            }
        });
        tokio::time::sleep(Duration::from_millis(2900)).await;
        assert_eq!(reads.load(SeqCst), 0, "read before Accept");
        assert!(files_in(&dir).is_empty(), "on disk before Accept: {:?}", files_in(&dir));
        b.accept(1);
        let placed = t.await.unwrap().expect("accepted: kept");
        assert_eq!(std::fs::read(&placed).unwrap(), data);
        assert_eq!(files_in(&dir), vec!["report.bin".to_string()]);
        std::fs::remove_file(&placed).unwrap();

        // Declined: stopped, none of it read, nothing on disk
        b.asking.lock().unwrap().insert(2);
        let src = Source::new(data.clone());
        let (reads, stopped) = (src.reads.clone(), src.stopped.clone());
        let t = tokio::spawn({
            let (b, dir) = (b.clone(), dir.clone());
            async move {
                let mut src = src;
                b.take(2, &dir, "report.bin", 3 << 20, "Office PC", &mut src, &none).await
            }
        });
        tokio::time::sleep(Duration::from_millis(300)).await;
        b.stop(2);
        assert_eq!(t.await.unwrap(), Err("stopped"));
        assert!(stopped.load(SeqCst) && reads.load(SeqCst) == 0);
        assert!(files_in(&dir).is_empty());

        // Never answered: stopped once the card's wait is over (0.9 s here),
        // before the Zirah's; nothing on disk
        carry::back::shorter_clock(600);
        b.asking.lock().unwrap().insert(3);
        let mut src = Source::new(data.clone());
        let t0 = Instant::now();
        assert_eq!(b.take(3, &dir, "report.bin", 3 << 20, "Office PC", &mut src, &none).await, Err("stopped"));
        assert!(t0.elapsed() >= Duration::from_millis(900) && t0.elapsed() < carry::back::send_wait());
        assert!(src.stopped.load(SeqCst) && src.reads.load(SeqCst) == 0);
        assert!(files_in(&dir).is_empty());

        // Always: read at once
        let b = Back::new(Takes::Always);
        let mut src = Source::new(data.clone());
        let placed = b.take(4, &dir, "report.bin", 3 << 20, "Office PC", &mut src, &none).await.unwrap();
        assert_eq!(std::fs::read(&placed).unwrap().len(), data.len());
        carry::back::shorter_clock(1);
        let _ = std::fs::remove_dir_all(&dir);
    }

    // Pages spooled while Never is chosen, or printing here is turned off,
    // aren't kept (the review's L1): spooling stops, or the pages go after
    #[tokio::test]
    async fn pages_refused_while_they_come() {
        let dir = std::env::temp_dir().join(format!("zirah-remote-test-{}-pages", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        let pdf = |d: &Path| {
            let one = d.join("one");
            std::fs::create_dir_all(&one).unwrap();
            std::fs::write(one.join("print-1.pdf"), b"%PDF").unwrap();
            one.join("print-1.pdf")
        };
        let b = Back::new(Takes::Ask);
        assert_eq!(b.pages_refused(), None);
        assert_eq!(b.keep_pages(Job { n: 1, title: String::new(), copies: 1, pdf: pdf(&dir) }), Ok(()));
        b.dismiss(1);
        b.set_takes(Takes::Never);
        let p = pdf(&dir);
        assert_eq!(b.keep_pages(Job { n: 2, title: String::new(), copies: 1, pdf: p.clone() }), Err("stopped"));
        assert!(!p.exists() && b.waiting.lock().unwrap().is_none());
        let b = Back::new(Takes::Always);
        b.turned_off(true, false);
        assert_eq!(b.pages_refused(), Some("off"));
        let p = pdf(&dir);
        assert_eq!(b.keep_pages(Job { n: 3, title: String::new(), copies: 1, pdf: p.clone() }), Err("off"));
        assert!(!p.exists());
        // While spooling: it stops at the next piece, nothing kept
        let mut src = Source::new(b"%PDF-1.7\n".repeat(100_000));
        let refused = std::sync::atomic::AtomicBool::new(false);
        let cache = dir.join("print");
        let r = {
            let refused = &refused;
            let ask = move || refused.load(std::sync::atomic::Ordering::SeqCst).then_some("stopped");
            refused.store(true, std::sync::atomic::Ordering::SeqCst);
            spool(&cache, 5, "Office PC", &mut src, &ask).await
        };
        assert_eq!(r, Err("stopped"));
        assert!(src.stopped.load(std::sync::atomic::Ordering::SeqCst));
        assert!(std::fs::read_dir(&cache).map(|d| d.count()).unwrap_or(0) == 0, "nothing kept");
        let _ = std::fs::remove_dir_all(&dir);
    }

    // A connection coming back after its line dropped: the choice as the
    // screen says it, nothing else of before (the re-review's low 2)
    #[test]
    fn coming_back_keeps_the_persons_choice() {
        for t in [Takes::Ask, Takes::Always, Takes::Never] {
            let b = Back::new(Takes::Ask);
            b.set_takes(t);
            b.stop(3);
            b.print_off.store(true, std::sync::atomic::Ordering::SeqCst);
            let again = b.afresh();
            assert_eq!(again.takes(), t, "as the screen says");
            assert!(again.stopped.lock().unwrap().is_empty() && !again.print_off.load(std::sync::atomic::Ordering::SeqCst), "nothing else of before");
        }
    }

    // At start, only .part files this app named go, and only quiet ones
    #[test]
    fn sweep_only_our_own_parts() {
        let dir = std::env::temp_dir().join(format!("zirah-remote-test-{}-sweep", std::process::id()));
        let _ = std::fs::remove_dir_all(&dir);
        std::fs::create_dir_all(&dir).unwrap();
        let old = SystemTime::now() - Duration::from_secs(7200);
        let put = |name: &str, aged: bool| {
            let f = std::fs::File::create(dir.join(name)).unwrap();
            if aged {
                f.set_modified(old).unwrap();
            }
        };
        put(".zirah-remote-7-1767225600123456789.part", true);
        put(".zirah-remote-8-1767225600123456789.part", false);
        for other in [".zirah-remote-x-1.part", "zirah-remote-1-2.part", ".zirah-remote-1-2.part.txt", ".zirah-remote-1-2-3.part", ".zirah-remote--2.part", "report.part", "report.pdf"] {
            put(other, true);
        }
        std::fs::create_dir(dir.join(".zirah-remote-9-1.part")).unwrap();
        #[cfg(unix)]
        {
            let outside = dir.join("outside.txt");
            std::fs::write(&outside, b"keep").unwrap();
            std::os::unix::fs::symlink(&outside, dir.join(".zirah-remote-10-1.part")).unwrap();
        }
        assert!(ours(".zirah-remote-7-1767225600123456789.part") && !ours(".zirah-remote-7.part"));
        assert_eq!(sweep_parts(&dir, Duration::from_secs(3600)), 1);
        let left = files_in(&dir);
        assert!(!left.contains(&".zirah-remote-7-1767225600123456789.part".to_string()));
        assert!(left.contains(&".zirah-remote-8-1767225600123456789.part".to_string()), "a fresh one stays");
        assert!(left.contains(&".zirah-remote-9-1.part".to_string()) && left.contains(&"report.part".to_string()));
        #[cfg(unix)]
        assert!(left.contains(&".zirah-remote-10-1.part".to_string()) && std::fs::read(dir.join("outside.txt")).unwrap() == b"keep");
        assert_eq!(sweep_parts(&dir.join("not there"), Duration::ZERO), 0);
        // (only the person's own: one of another person's stays; a test can't
        // give a file away, so the check itself is asked)
        #[cfg(unix)]
        {
            let m = std::fs::symlink_metadata(dir.join("report.pdf")).unwrap();
            assert!(owned_by(&m, person()) && !owned_by(&m, person().wrapping_add(1)));
        }
        let _ = std::fs::remove_dir_all(&dir);
    }

    #[tokio::test]
    async fn the_persons_word_on_a_file() {
        let b = Arc::new(Back::default());
        assert!(b.accepted(1).await, "not asked: taken");
        b.asking.lock().unwrap().insert(2);
        let w = tokio::spawn({
            let b = b.clone();
            async move { b.accepted(2).await }
        });
        tokio::time::sleep(Duration::from_millis(30)).await;
        b.accept(2);
        assert!(w.await.unwrap());
        b.asking.lock().unwrap().insert(3);
        let w = tokio::spawn({
            let b = b.clone();
            async move { b.accepted(3).await }
        });
        tokio::time::sleep(Duration::from_millis(30)).await;
        b.stop(3);
        assert!(!w.await.unwrap(), "declined");
        // The connection's end: what was asked about is declined
        b.asking.lock().unwrap().insert(4);
        b.end();
        assert!(!b.accepted(4).await);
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
        let to = place(&part, &d, "notes.txt", "Z").unwrap();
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

    /// A folder's time, as a job's age: on Windows a folder opens only with
    /// FILE_FLAG_BACKUP_SEMANTICS, and its time is set with
    /// FILE_WRITE_ATTRIBUTES (File::open says "Access is denied")
    fn folder_time(dir: &Path, when: SystemTime) {
        #[cfg(windows)]
        let f = {
            use std::os::windows::fs::OpenOptionsExt;
            std::fs::OpenOptions::new().access_mode(0x0100).custom_flags(0x0200_0000).open(dir).unwrap()
        };
        #[cfg(not(windows))]
        let f = std::fs::File::open(dir).unwrap();
        f.set_modified(when).unwrap();
    }

    #[test]
    fn printed_pages_kept_within_bounds() {
        let d = scratch("tidy");
        let now = SystemTime::now();
        let job = |name: &str, size: usize, age: u64| {
            let j = d.join(name);
            std::fs::create_dir_all(&j).unwrap();
            std::fs::write(j.join("print-1.pdf"), vec![b'x'; size]).unwrap();
            folder_time(&j, now - Duration::from_secs(age));
        };
        job("old", 10, 3 * 86400);
        job("a", 400, 300);
        job("b", 300, 200);
        job("c", 200, 100);
        let left = || {
            let mut v: Vec<String> = std::fs::read_dir(&d).unwrap().flatten().map(|e| e.file_name().to_string_lossy().into_owned()).collect();
            v.sort();
            v
        };
        // 900 here, 500 more to come, 1000 at most: the oldest goes (and the day-old one anyway)
        tidy(&d, KEEP, 1000, 500);
        assert_eq!(left(), vec!["b", "c"]);
        tidy(&d, KEEP, 1000, 600);
        assert_eq!(left(), vec!["c"]);
        tidy(&d, KEEP, 1000, 0);
        assert!(d.join("c").exists(), "within bounds: kept");
        let _ = std::fs::remove_dir_all(&d);
    }

    #[cfg(target_os = "macos")]
    #[test]
    fn marked_as_from_elsewhere() {
        let d = scratch("mark");
        let p = d.join("f.txt");
        std::fs::write(&p, b"x").unwrap();
        assert!(mark(&p, "Z"));
        let o = std::process::Command::new("/usr/bin/xattr").arg("-p").arg("com.apple.quarantine").arg(&p).output().unwrap();
        let v = String::from_utf8_lossy(&o.stdout);
        assert!(v.starts_with("0081;") && v.trim_end().ends_with(";Zirah Remote;"), "{v}");
        assert!(!mark(&d.join("not there"), "Z"), "a mark that couldn't be made says so");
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
        let p = d.join("print-1.pdf");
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
