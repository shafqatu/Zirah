//! Files dropped on the window, to the Zirah's Downloads (for work, desk
//! "files"; src/remote/CONTRACT.md "Clipboard pictures and dropped files").
//! One after another, each on a stream of its own below the picture and the
//! keys (line::app::Session::send_file paces it), and each waits for the
//! Zirah's word on it (FILE_GOT) before the next goes. Only files: a folder
//! is said back, not walked. The page hears it all on the connection's channel:
//!
//!   files     {"items": [{"n", "name", "size"}], "skipped": [{"name", "why"}]}
//!   fileSent  {"n", "sent"}               (a few times a second)
//!   fileDone  {"n", "ok", "why"}          (why: room, big, many, locked, off,
//!                                          short, error, stopped, gone)
use line::app::Session;
use serde_json::json;
use std::collections::{HashMap, VecDeque};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, AtomicU32, Ordering};
use std::sync::{Arc, Mutex};
use std::time::{Duration, Instant};
use tauri::ipc::{Channel, InvokeResponseBody};
use tokio::sync::oneshot;

/// The most one drop takes (more are said back as "many")
pub const MOST_DROPPED: usize = 1000;
/// The biggest file (src/remote/line/src/carry.rs MOST_FILE)
pub const MOST_FILE: u64 = line::carry::MOST_FILE;

struct Item {
    n: u32,
    path: PathBuf,
    name: String,
    size: u64,
}

#[derive(Default)]
pub struct Queue {
    pending: Mutex<VecDeque<Item>>,
    running: AtomicBool,
    stop: AtomicBool,
    next: AtomicU32,
    waits: Mutex<HashMap<u32, oneshot::Sender<(bool, String)>>>,
}

/// What went, as the page's JSON
fn msg(v: serde_json::Value) -> InvokeResponseBody {
    crate::json_msg(v)
}

impl Queue {
    /// Dropped on the window: the files queued (a folder, a file too big or
    /// one past the most, said back), and the sender started if it waits.
    /// The message for the page
    pub fn add(self: &Arc<Self>, paths: Vec<PathBuf>, session: Arc<Session>, events: Channel<InvokeResponseBody>) -> InvokeResponseBody {
        let mut items = Vec::new();
        let mut skipped = Vec::new();
        {
            let mut pending = self.pending.lock().unwrap();
            for (i, path) in paths.into_iter().enumerate() {
                let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
                let shown = if name.is_empty() { path.to_string_lossy().into_owned() } else { name.clone() };
                if i >= MOST_DROPPED || pending.len() >= MOST_DROPPED {
                    skipped.push(json!({"name": shown, "why": "many"}));
                    continue;
                }
                // (a link to a file is that file: the person dropped it)
                let meta = match std::fs::metadata(&path) {
                    Ok(m) => m,
                    Err(_) => {
                        skipped.push(json!({"name": shown, "why": "unreadable"}));
                        continue;
                    }
                };
                if meta.is_dir() {
                    skipped.push(json!({"name": shown, "why": "folder"}));
                    continue;
                }
                if !meta.is_file() || name.is_empty() {
                    skipped.push(json!({"name": shown, "why": "error"}));
                    continue;
                }
                if meta.len() > MOST_FILE {
                    skipped.push(json!({"name": shown, "why": "big"}));
                    continue;
                }
                let n = self.next.fetch_add(1, Ordering::Relaxed) + 1;
                items.push(json!({"n": n, "name": name, "size": meta.len()}));
                pending.push_back(Item { n, path, name, size: meta.len() });
            }
        }
        if !items.is_empty() && !self.running.swap(true, Ordering::SeqCst) {
            let me = self.clone();
            tauri::async_runtime::spawn(async move { me.run(session, events).await });
        }
        msg(json!({"type": "files", "items": items, "skipped": skipped}))
    }

    /// Stop: the one going now and those waiting
    pub fn stop(&self) {
        if self.running.load(Ordering::SeqCst) {
            self.stop.store(true, Ordering::SeqCst);
        }
    }

    /// The Zirah's word on file `n` (FILE_GOT)
    pub fn got(&self, n: u32, ok: bool, why: String) {
        if let Some(tx) = self.waits.lock().unwrap().remove(&n) {
            let _ = tx.send((ok, why));
        }
    }

    async fn run(self: Arc<Self>, session: Arc<Session>, events: Channel<InvokeResponseBody>) {
        loop {
            loop {
                let item = self.pending.lock().unwrap().pop_front();
                let Some(item) = item else { break };
                if self.stop.load(Ordering::SeqCst) {
                    let _ = events.send(msg(json!({"type": "fileDone", "n": item.n, "ok": false, "why": "stopped"})));
                    continue;
                }
                let (ok, why) = self.one(&session, &events, &item).await;
                let _ = events.send(msg(json!({"type": "fileDone", "n": item.n, "ok": ok, "why": why})));
                if why == "gone" {
                    // (the connection went: the rest can't go either)
                    self.stop.store(true, Ordering::SeqCst);
                }
            }
            self.stop.store(false, Ordering::SeqCst);
            self.running.store(false, Ordering::SeqCst);
            // (one dropped as it ended goes now)
            if self.pending.lock().unwrap().is_empty() || self.running.swap(true, Ordering::SeqCst) {
                break;
            }
        }
    }

    async fn one(&self, session: &Session, events: &Channel<InvokeResponseBody>, item: &Item) -> (bool, String) {
        let Ok(file) = tokio::fs::File::open(&item.path).await else { return (false, "gone".into()) };
        let (tx, rx) = oneshot::channel();
        self.waits.lock().unwrap().insert(item.n, tx);
        let mut told = Instant::now();
        let n = item.n;
        let sent = session
            .send_file(n, &item.name, item.size, file, |done| {
                if told.elapsed() >= Duration::from_millis(250) {
                    told = Instant::now();
                    let _ = events.send(msg(json!({"type": "fileSent", "n": n, "sent": done})));
                }
            }, &self.stop)
            .await;
        let _ = events.send(msg(json!({"type": "fileSent", "n": n, "sent": if sent.is_ok() { item.size } else { 0 }})));
        // The Zirah's word: after the whole file (it writes the last of it and
        // puts it in place), or soon after it stopped taking it (and why)
        let wait = match &sent {
            Ok(()) => Duration::from_secs(330),
            Err(e) if e == "refused" => Duration::from_secs(5),
            Err(_) => Duration::ZERO,
        };
        let word = if wait.is_zero() { None } else { tokio::time::timeout(wait, rx).await.ok().and_then(|r| r.ok()) };
        self.waits.lock().unwrap().remove(&n);
        match (sent, word) {
            (_, Some((ok, why))) => (ok, if ok { String::new() } else { why }),
            (Ok(()), None) => (false, "error".into()),
            (Err(e), None) => (false, if e == "stopped" || e == "short" { e } else if e == "refused" { "error".into() } else { "gone".into() }),
        }
    }
}
