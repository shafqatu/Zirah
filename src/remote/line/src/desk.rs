//! Zirah Remote for work (CONTRACT.md "For work"): what the two ends add to
//! the picture and the keys. Each part is offered in HELLO and HELLO_BACK
//! ("desk": a list of names) and used only when both ends named it, so an
//! app or a Zirah without it (remote-v0.1.0) works on as before.
//!
//! The line only carries these: it checks each message's shape and size and
//! how often it comes, never decides anything about people (the shell does),
//! and passes nothing on in "see only".
use serde_json::json;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::Instant;

/// The Zirah types with the app computer's layout (LAYOUT, LAYOUT_SET)
pub const LAYOUT: &str = "layout";
/// Text as an input method on the app's computer composed it (TEXT)
pub const TEXT: &str = "text";
/// The Zirah's lock and power menu, from the app's bar (ASK)
pub const POWER: &str = "power";

/// The Zirah takes ⌘ from an app on a Mac as a Mac keyboard's (no message:
/// the shell tells Zirah's input plugin; an app before this sent ⌘ as Super)
pub const MAC_KEYS: &str = "mac-keys";

/// The Zirah's sound plays on the app's computer (sound.rs: SOUND datagrams)
pub const SOUND: &str = "sound";
/// The app computer's microphone on the Zirah, once asked (ASK, MIC; sound.rs: MIC datagrams)
pub const MIC: &str = "mic";

/// Pictures on the clipboard both ways, and text longer than the control
/// stream takes (carry.rs: CLIP streams, CLIP_SET); text that fits goes as
/// CLIPBOARD, as it did before
pub const PICTURES: &str = "pictures";
/// Files dropped on the app's window go to the Zirah's Downloads (carry.rs:
/// FILE streams, FILE_GOT)
pub const FILES: &str = "files";

/// The Zirah's printer for the app's computer ("On <computer>"): what's
/// printed to it goes to the app as a PDF, and its computer's own print
/// window opens (carry.rs: PRINT streams, PRINT_GOT)
pub const PRINT: &str = "print";
/// Files › Send to <computer> on the Zirah: into that computer's Downloads
/// (carry.rs: SEND streams, SEND_GOT)
pub const SEND: &str = "send";

/// What this line can do, on either end
pub const OFFER: &[&str] = &[LAYOUT, TEXT, POWER, MAC_KEYS, SOUND, MIC, PICTURES, FILES, PRINT, SEND];

/// The text clipboard, both ways (CLIPBOARD): every app has it from protocol 1,
/// so it's never in "desk"; only the Zirah's rules name it (with it off, so
/// are "pictures")
pub const CLIPBOARD: &str = "clipboard";
/// Copying one way only, as the Zirah's rules may turn it off (the board
/// A13): from the Zirah to the app (text and pictures), or from the app to
/// the Zirah. Both off is CLIPBOARD off, as apps before 0.9.14 know it
pub const COPY_FROM: &str = "copy-from";
pub const COPY_TO: &str = "copy-to";

/// What the Zirah's rules may turn off (CONTRACT.md "Rules"), by these names:
/// the shell says which ("off" in start and rules), HELLO_BACK names them
/// ("off") and leaves them out of "desk", and a connection already live
/// loses one at once (TURNED_OFF)
pub const RULED: &[&str] = &[CLIPBOARD, COPY_FROM, COPY_TO, FILES, SEND, PRINT, SOUND, MIC];

/// Whether `what` is off by a list of RULED's names: copying both ways is
/// the clipboard (and its pictures), one way is that way or the clipboard
pub fn off_in(list: &[String], what: &str) -> bool {
    let has = |n: &str| list.iter().any(|o| o == n);
    match what {
        CLIPBOARD | PICTURES => has(CLIPBOARD) || (has(COPY_FROM) && has(COPY_TO)),
        COPY_FROM | COPY_TO => has(what) || has(CLIPBOARD),
        _ => has(what),
    }
}

/// The Zirah's rules' list as the shell (or a Zirah, to the app) said it: the
/// names of RULED only, each once, in RULED's order
pub fn ruled(theirs: &serde_json::Value) -> Vec<String> {
    let said: Vec<&str> = theirs.as_array().map(|a| a.iter().take(32).filter_map(|x| x.as_str()).collect()).unwrap_or_default();
    RULED.iter().filter(|r| said.contains(r)).map(|r| r.to_string()).collect()
}

/// What this Zirah offers with some parts turned off: OFFER without them
/// ("clipboard" off takes "pictures" too)
pub fn offer_without(off: &[String]) -> Vec<&'static str> {
    OFFER.iter().copied().filter(|w| !off_in(off, w)).collect()
}

/// The parts turned off during a connection (the Zirah's rules changed):
/// one for each connection from the moment it comes, kept with it in the
/// door's list and turned off there directly as the rules change (never
/// through a queue that may be full), and shared with the tasks that carry
/// copies, files and pages, which each hear the change (`until_off`): a part
/// turned off stops at once everywhere, even while one of them waits
#[derive(Clone, Debug)]
pub struct Cut(std::sync::Arc<(std::sync::RwLock<Vec<String>>, tokio::sync::watch::Sender<u32>)>);

impl Default for Cut {
    fn default() -> Self {
        Cut(std::sync::Arc::new((std::sync::RwLock::new(Vec::new()), tokio::sync::watch::channel(0).0)))
    }
}

impl Cut {
    pub fn off(&self, what: &str) -> bool {
        off_in(&self.0 .0.read().unwrap_or_else(|e| e.into_inner()), what)
    }
    /// These off too (RULED's names only): the ones that weren't before.
    /// Everyone waiting on the change hears it
    pub fn add(&self, names: &[String]) -> Vec<String> {
        let newly = {
            let mut list = self.0 .0.write().unwrap_or_else(|e| e.into_inner());
            let mut newly = Vec::new();
            for n in names {
                if RULED.contains(&n.as_str()) && !list.contains(n) {
                    list.push(n.clone());
                    newly.push(n.clone());
                }
            }
            newly
        };
        if !newly.is_empty() {
            self.0 .1.send_modify(|g| *g = g.wrapping_add(1));
        }
        newly
    }
    pub fn names(&self) -> Vec<String> {
        self.0 .0.read().unwrap_or_else(|e| e.into_inner()).clone()
    }
    /// Hears each change from now on (a change is never lost: the latest is kept)
    pub fn watch(&self) -> tokio::sync::watch::Receiver<u32> {
        self.0 .1.subscribe()
    }
    /// Comes once `what` is off (at once if it is already)
    pub async fn until_off(&self, what: &str) {
        let mut changes = self.watch();
        while !self.off(what) {
            if changes.changed().await.is_err() {
                return std::future::pending().await;
            }
        }
    }
}

static APP_SOUND: AtomicBool = AtomicBool::new(false);
static APP_MIC: AtomicBool = AtomicBool::new(false);

/// The app's end: whether its page can play Opus and make it from the
/// microphone (a web view without them says neither, so neither is offered)
pub fn app_can(sound: bool, mic: bool) {
    APP_SOUND.store(sound, Ordering::Relaxed);
    APP_MIC.store(mic, Ordering::Relaxed);
}

/// What the app's end offers in HELLO: everything but what its page can't
pub fn app_offer() -> Vec<&'static str> {
    offer_for(APP_SOUND.load(Ordering::Relaxed), APP_MIC.load(Ordering::Relaxed))
}

/// Paired Zirahs (their key ids) the person takes no files or pages from:
/// "Never" on that Zirah's card in the app (the board A13, the app's own
/// layer under the Zirah's rules). Print and Send to aren't offered them
static NEVER_BACK: std::sync::Mutex<Vec<String>> = std::sync::Mutex::new(Vec::new());

/// The app's end: which paired Zirahs it takes no files or pages from (at
/// most 4096, each a key id)
pub fn app_never_back(ids: Vec<String>) {
    *NEVER_BACK.lock().unwrap_or_else(|e| e.into_inner()) = ids.into_iter().take(4096).collect();
}

static OFFER_NONE: AtomicBool = AtomicBool::new(false);

/// For test tools only (the whole-line check): this end offers no part for
/// work, as an app from before "desk" did, which has the clipboard all the same
#[doc(hidden)]
pub fn app_offer_none(on: bool) {
    OFFER_NONE.store(on, Ordering::Relaxed);
}

/// What the app's end offers in HELLO to the Zirah with this key id (none
/// while pairing): app_offer, without print and send for one it takes none from
pub fn app_offer_to(id: Option<&str>) -> Vec<&'static str> {
    if OFFER_NONE.load(Ordering::Relaxed) {
        return Vec::new();
    }
    let never = id.is_some_and(|id| NEVER_BACK.lock().unwrap_or_else(|e| e.into_inner()).iter().any(|n| n == id));
    app_offer().into_iter().filter(|w| !never || (*w != PRINT && *w != SEND)).collect()
}

fn offer_for(sound: bool, mic: bool) -> Vec<&'static str> {
    OFFER.iter().copied().filter(|w| (*w != SOUND || sound) && (*w != MIC || mic)).collect()
}

/// The longest TEXT (the app cuts longer text at a letter's edge)
pub const MOST_TEXT: usize = 1024;

/// What both ends said they do
#[derive(Clone, Debug, Default, PartialEq)]
pub struct Agreed(Vec<String>);

impl Agreed {
    /// Theirs ("desk" in their hello: a list of names, or nothing) with ours
    pub fn of(theirs: &serde_json::Value, ours: &[&str]) -> Agreed {
        let mut v: Vec<String> = theirs
            .as_array()
            .map(|a| a.iter().filter_map(|x| x.as_str()).filter(|x| ours.contains(x)).map(String::from).collect())
            .unwrap_or_default();
        v.sort();
        v.dedup();
        Agreed(v)
    }
    pub fn has(&self, what: &str) -> bool {
        self.0.iter().any(|x| x == what)
    }
    pub fn names(&self) -> &[String] {
        &self.0
    }
}

/// An XKB layout or variant name as Zirah has them ("us", "fr", "mac",
/// "nodeadkeys", "dvorak-intl", "macOS"): letters, digits, _ and -
pub fn xkb_name(s: &str, most: usize, empty_ok: bool) -> bool {
    (empty_ok || !s.is_empty()) && s.len() <= most && s.bytes().all(|b| b.is_ascii_alphanumeric() || b == b'_' || b == b'-')
}

/// The XKB options an app may ask for with its layout (LAYOUT "options"),
/// only these, whole: "numpad:mac", the keypad always types digits as a Mac's
/// does (a Mac has no Num Lock; the Zirah's keyboard for the app starts with
/// it off, when the keypad is arrows, Home, End and Delete)
pub const XKB_OPTIONS: &[&str] = &["numpad:mac"];

/// What may go on from text an input method composed: no control
/// characters (Enter and Tab are keys), MOST_TEXT bytes at most
pub fn clean_text(body: &[u8]) -> Option<String> {
    let text = std::str::from_utf8(body).ok()?;
    let clean: String = text.chars().filter(|c| !c.is_control() && *c != '\u{2028}' && *c != '\u{2029}').collect();
    (!clean.is_empty() && clean.len() <= MOST_TEXT).then_some(clean)
}

/// Text cut into pieces the line takes, each ending at a letter's edge
pub fn pieces(text: &str) -> Vec<String> {
    let mut out = Vec::new();
    let mut cur = String::new();
    for c in text.chars() {
        if cur.len() + c.len_utf8() > MOST_TEXT {
            out.push(std::mem::take(&mut cur));
        }
        cur.push(c);
    }
    if !cur.is_empty() {
        out.push(cur);
    }
    out
}

/// ASK's byte to the screen's program
pub mod ask {
    pub const POWER: u8 = 1;
    pub const MIC_ON: u8 = 2;
    pub const MIC_OFF: u8 = 3;
}

/// So many at once, then so many a second (the app counts the Zirah's copies with one too)
pub struct Bucket {
    left: f64,
    most: f64,
    per_sec: f64,
    at: Instant,
}

impl Bucket {
    pub fn new(most: f64, per_sec: f64) -> Self {
        Bucket { left: most, most, per_sec, at: Instant::now() }
    }
    /// How long until one may be taken (zero: now)
    pub fn wait(&self, now: Instant) -> std::time::Duration {
        let left = (self.left + self.per_sec * now.saturating_duration_since(self.at).as_secs_f64()).min(self.most);
        if left >= 1.0 || self.per_sec <= 0.0 {
            std::time::Duration::ZERO
        } else {
            std::time::Duration::from_secs_f64((1.0 - left) / self.per_sec)
        }
    }
    pub fn take(&mut self, now: Instant) -> bool {
        self.take_n(now, 1.0)
    }
    /// So many at once, or none
    pub fn take_n(&mut self, now: Instant, n: f64) -> bool {
        self.left = (self.left + self.per_sec * now.saturating_duration_since(self.at).as_secs_f64()).min(self.most);
        self.at = now;
        if self.left >= n {
            self.left -= n;
            true
        } else {
            false
        }
    }
}

/// With the clipboard turned off by the Zirah's rules, typed text is what
/// typing gives, not a paste by another road (review L7): each piece at most
/// so many letters (an input method's longest phrase fits: Chinese commits a
/// few words at a time, Hindi and Arabic a word), and letters at most at a
/// fast typist's pace, with a short burst for a phrase
pub const MOST_TYPED: usize = 32;
const TYPED_PER_SEC: f64 = 16.0;

/// The Zirah's side, one connection: from the app to the screen's program
/// and back. Each message's own checks are here, so door.rs only routes.
pub struct Desk {
    agreed: Agreed,
    using: bool,
    text: Bucket,
    /// Letters typed, counted only while the clipboard is off (MOST_TYPED)
    typed: Bucket,
    layout: Bucket,
    ask: Bucket,
    mic: Bucket,
    clips: Bucket,
    /// The microphone was asked on and not off since, or the Zirah said it's
    /// on: only then does an off go (once), so offs can't flood the shell
    mic_wanted: bool,
    /// What the Zirah's rules turned off since (desk.rs RULED), shared with
    /// the streams that carry those parts
    cut: Cut,
    /// Of those, what the app was told (TURNED_OFF), so each is said once
    told: Vec<String>,
}

impl Desk {
    /// `using`: see and use (the shell's word); see only takes none of these
    pub fn new(agreed: Agreed, using: bool) -> Self {
        Self::with_cut(agreed, using, Cut::default())
    }

    /// With the connection's own Cut (the door's list keeps it, and turns
    /// parts off in it as the rules change)
    pub fn with_cut(agreed: Agreed, using: bool, cut: Cut) -> Self {
        Desk {
            agreed,
            using,
            text: Bucket::new(64.0, 30.0),
            typed: Bucket::new(MOST_TYPED as f64, TYPED_PER_SEC),
            layout: Bucket::new(4.0, 2.0),
            ask: Bucket::new(4.0, 1.0),
            // a packet each 20 ms, and some that came close together after a bump
            mic: Bucket::new(100.0, 60.0),
            clips: Bucket::new(4.0, 1.0),
            mic_wanted: false,
            cut,
            told: Vec::new(),
        }
    }

    /// A part both ends agreed on, and not turned off since
    pub fn has(&self, what: &str) -> bool {
        self.agreed.has(what) && !self.cut.off(what)
    }

    /// What's on now: the parts agreed, less those turned off
    pub fn names(&self) -> Vec<String> {
        self.agreed.names().iter().filter(|n| !self.cut.off(n)).cloned().collect()
    }

    /// Copies made on the Zirah go to the app (the text clipboard, every
    /// app's), unless the rules turned copying from the Zirah off
    pub fn copy_from_on(&self) -> bool {
        !self.cut.off(COPY_FROM)
    }

    /// Shared with the tasks that carry copies, files and pages
    pub fn cut(&self) -> Cut {
        self.cut.clone()
    }

    /// The Zirah's rules now turn these off (RULED's names): what this
    /// connection had and loses now, to tell its app (TURNED_OFF)
    pub fn turn_off(&mut self, off: &[String]) -> Vec<String> {
        self.cut.add(off);
        self.newly_off()
    }

    /// What its Cut has turned off (here, or by the door directly) that this
    /// connection had and its app wasn't told yet, in the order turned off.
    /// The text clipboard is every connection's, each way; the others only
    /// where agreed. Copying off both ways, one at a time, is the clipboard
    /// off too, which an app before 0.9.14 knows
    pub fn newly_off(&mut self) -> Vec<String> {
        let mut names = self.cut.names();
        if self.cut.off(CLIPBOARD) && !names.iter().any(|n| n == CLIPBOARD) {
            names.push(CLIPBOARD.to_string());
        }
        let copying = |n: &str| n == CLIPBOARD || n == COPY_FROM || n == COPY_TO;
        let newly: Vec<String> =
            names.into_iter().filter(|n| (copying(n) || self.agreed.has(n)) && !self.told.contains(n)).collect();
        self.told.extend(newly.iter().cloned());
        if newly.iter().any(|n| n == MIC) {
            self.mic_wanted = false;
        }
        newly
    }

    pub fn agreed(&self) -> &Agreed {
        &self.agreed
    }

    /// The Zirah's sound goes to the app (see and use only: a person who only
    /// sees isn't sent the sound, and the speakers here keep it)
    pub fn sound(&self) -> bool {
        self.using && self.has(SOUND)
    }

    /// A copy from the app on a CLIP stream (see and use, "pictures"; at most
    /// a few at once, then one a second): what goes to the screen's program
    pub fn clip(&mut self, body: &[u8], now: Instant) -> Option<(u8, Vec<u8>)> {
        if !self.pictures_in() {
            return None;
        }
        crate::carry::read_clip(body)?;
        self.clips.take(now).then(|| (crate::media::to_screen::CLIP, body.to_vec()))
    }

    /// A copy from the app on the control stream (CLIPBOARD, every app; see
    /// and use): with the CLIP streams', at most a few at once, then one a second
    pub fn clipboard(&mut self, now: Instant) -> bool {
        self.using && !self.cut.off(COPY_TO) && self.clips.take(now)
    }

    /// Files dropped on the app's window may come (see and use, "files")
    pub fn files(&self) -> bool {
        self.using && self.has(FILES)
    }

    /// Copies made on the Zirah go to the app on CLIP streams (see and use,
    /// "pictures"), unless copying from the Zirah is off
    pub fn pictures(&self) -> bool {
        self.using && self.has(PICTURES) && !self.cut.off(COPY_FROM)
    }

    /// Copies from the app come on CLIP streams of its own (see and use,
    /// "pictures"), unless copying to the Zirah is off
    pub fn pictures_in(&self) -> bool {
        self.using && self.has(PICTURES) && !self.cut.off(COPY_TO)
    }

    /// Pages printed on the Zirah may go to the app (see and use, "print")
    pub fn print(&self) -> bool {
        self.using && self.has(PRINT)
    }

    /// Files sent from the Zirah's Files may go to the app (see and use, "send")
    pub fn send(&self) -> bool {
        self.using && self.has(SEND)
    }

    /// A datagram from the app: its microphone (MIC, well made, not too
    /// often) goes to the screen's program, which uses it only while the
    /// shell said the microphone is on
    pub fn mic_datagram(&mut self, d: &[u8], now: Instant) -> Option<(u8, Vec<u8>)> {
        if !self.using || !self.has(MIC) {
            return None;
        }
        crate::sound::read(crate::sound::MIC, d)?;
        self.mic.take(now).then(|| (crate::media::to_screen::MIC, d.to_vec()))
    }

    /// A control message from the app that is one of these: what goes to the
    /// screen's program (kind and body), if anything
    pub fn from_app(&mut self, k: u8, body: &[u8], now: Instant) -> Option<(u8, Vec<u8>)> {
        use crate::media::to_screen;
        use crate::wire::kind;
        if !self.using {
            return None;
        }
        match k {
            kind::LAYOUT if self.agreed.has(LAYOUT) => {
                let v: serde_json::Value = serde_json::from_slice(body).ok()?;
                let layout = v["layout"].as_str()?;
                let variant = v["variant"].as_str().unwrap_or("");
                if !xkb_name(layout, 32, false) || !xkb_name(variant, 48, true) || !self.layout.take(now) {
                    return None;
                }
                // (options: one of XKB_OPTIONS, or none; another is left out, the layout still goes)
                let mut out = json!({"layout": layout, "variant": variant});
                if let Some(o) = v["options"].as_str().filter(|o| XKB_OPTIONS.contains(o)) {
                    out["options"] = json!(o);
                }
                Some((to_screen::LAYOUT, out.to_string().into_bytes()))
            }
            kind::TEXT if self.has(TEXT) => {
                let text = clean_text(body)?;
                if self.cut.off(COPY_TO) {
                    // (letters as Unicode counts them: a Hindi letter and its
                    // vowel sign are two, an emoji with its skin tone two)
                    let letters = text.chars().count();
                    if letters > MOST_TYPED || !self.typed.take_n(now, letters as f64) {
                        return None;
                    }
                }
                self.text.take(now).then(|| (to_screen::TEXT, text.into_bytes()))
            }
            kind::ASK => {
                let v: serde_json::Value = serde_json::from_slice(body).ok()?;
                let what = match v["what"].as_str()? {
                    "power" if self.has(POWER) => ask::POWER,
                    "mic" if self.has(MIC) && v["on"] == true => ask::MIC_ON,
                    "mic" if self.has(MIC) && v["on"] == false => ask::MIC_OFF,
                    _ => return None,
                };
                // (turning it off is never held back, but goes once)
                let go = match what {
                    ask::MIC_OFF => std::mem::replace(&mut self.mic_wanted, false),
                    _ if self.ask.take(now) => {
                        if what == ask::MIC_ON {
                            self.mic_wanted = true;
                        }
                        true
                    }
                    _ => false,
                };
                go.then(|| (to_screen::ASK, vec![what]))
            }
            _ => None,
        }
    }

    /// A message from the screen's program that is one of these: what goes to
    /// the app on the control stream (kind and body), if anything
    pub fn from_screen(&mut self, k: u8, body: &[u8]) -> Option<(u8, Vec<u8>)> {
        use crate::media::from_screen;
        use crate::wire::kind;
        match k {
            from_screen::LAYOUT_SET if self.agreed.has(LAYOUT) => {
                let v: serde_json::Value = serde_json::from_slice(body).ok()?;
                let layout = v["layout"].as_str().filter(|s| xkb_name(s, 32, false))?;
                let variant = v["variant"].as_str().filter(|s| xkb_name(s, 48, true)).unwrap_or("");
                Some((kind::LAYOUT_SET, json!({"layout": layout, "variant": variant, "ok": v["ok"] == true}).to_string().into_bytes()))
            }
            from_screen::MIC if self.has(MIC) => {
                let v: serde_json::Value = serde_json::from_slice(body).ok()?;
                let on = v["on"].as_bool()?;
                self.mic_wanted = on;
                let why = v["why"].as_str().filter(|w| matches!(*w, "asked" | "here" | "locked" | "error" | "see")).unwrap_or("asked");
                Some((kind::MIC, json!({"on": on, "why": why}).to_string().into_bytes()))
            }
            // (the Zirah's word on a copy from the app: it goes with copying to the Zirah)
            from_screen::CLIP_SET if self.pictures_in() && body.len() >= 5 => {
                let n = crate::wire::u32_at(body, 0);
                Some((kind::CLIP_SET, json!({"n": n, "ok": body[4] == 1}).to_string().into_bytes()))
            }
            _ => None,
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::media::{from_screen, to_screen};
    use crate::wire::kind;
    use std::time::Duration;

    fn all() -> Agreed {
        Agreed::of(&json!(OFFER), OFFER)
    }

    #[test]
    fn only_what_both_said() {
        assert_eq!(Agreed::of(&json!(null), OFFER), Agreed::default());
        assert_eq!(Agreed::of(&json!("layout"), OFFER), Agreed::default());
        let a = Agreed::of(&json!(["text", "teleport", 3, "text", "layout"]), OFFER);
        assert_eq!(a.names(), ["layout", "text"]);
        assert!(!a.has(POWER));
        assert!(!a.has("teleport"));
    }

    #[test]
    fn nothing_in_see_only_or_unagreed() {
        let now = Instant::now();
        let mut d = Desk::new(all(), false);
        assert!(d.from_app(kind::TEXT, "你好".as_bytes(), now).is_none());
        let mut d = Desk::new(Agreed::of(&json!(["layout"]), OFFER), true);
        assert!(d.from_app(kind::TEXT, "你好".as_bytes(), now).is_none());
        assert!(d.from_app(kind::ASK, br#"{"what":"power"}"#, now).is_none());
        assert!(d.from_app(kind::LAYOUT, br#"{"layout":"fr","variant":"mac"}"#, now).is_some());
    }

    #[test]
    fn layout_options_only_known_ones_whole() {
        let now = Instant::now();
        let mut d = Desk::new(all(), true);
        let (_, b) = d.from_app(kind::LAYOUT, br#"{"layout":"us","variant":"mac","options":"numpad:mac"}"#, now).unwrap();
        let v: serde_json::Value = serde_json::from_slice(&b).unwrap();
        assert_eq!(v, json!({"layout": "us", "variant": "mac", "options": "numpad:mac"}));
        // Another, a list, a piece of one or not a string: left out, and the layout still goes
        for (i, other) in [r#""terminate:ctrl_alt_bksp""#, r#""numpad:mac,ctrl:nocaps""#, r#""numpad:ma""#, r#""""#, "7", r#"["numpad:mac"]"#].iter().enumerate() {
            let at = now + Duration::from_secs(i as u64 + 1);
            let (_, b) = d.from_app(kind::LAYOUT, format!(r#"{{"layout":"us","variant":"mac","options":{other}}}"#).as_bytes(), at).unwrap();
            let v: serde_json::Value = serde_json::from_slice(&b).unwrap();
            assert_eq!(v, json!({"layout": "us", "variant": "mac"}), "{other}");
        }
    }

    #[test]
    fn layouts_are_names_only() {
        let now = Instant::now();
        let mut d = Desk::new(all(), true);
        let (k, b) = d.from_app(kind::LAYOUT, br#"{"layout":"fr","variant":"mac","name":"French","x":1}"#, now).unwrap();
        assert_eq!(k, to_screen::LAYOUT);
        let v: serde_json::Value = serde_json::from_slice(&b).unwrap();
        assert_eq!(v, json!({"layout": "fr", "variant": "mac"}));
        for bad in [r#"{"layout":"../../etc"}"#, r#"{"layout":"f r"}"#, r#"{"layout":""}"#, r#"{"layout":"us","variant":"a b"}"#, r#"{"variant":"mac"}"#, "fr"] {
            assert!(d.from_app(kind::LAYOUT, bad.as_bytes(), now).is_none(), "{bad}");
        }
        // four at once, then two a second
        let later = now + Duration::from_secs(10);
        let n = (0..10).filter(|_| d.from_app(kind::LAYOUT, br#"{"layout":"de"}"#, later).is_some()).count();
        assert_eq!(n, 4);
    }

    #[test]
    fn text_is_clean_and_short() {
        assert_eq!(clean_text("日本語".as_bytes()).as_deref(), Some("日本語"));
        assert_eq!(clean_text("a\u{0}b\r\nc\u{1b}[2J\u{2028}".as_bytes()).as_deref(), Some("abc[2J"));
        assert!(clean_text(b"\n\t").is_none());
        assert!(clean_text(&[0xff, 0xfe]).is_none());
        assert!(clean_text("é".repeat(600).as_bytes()).is_none());
        let p = pieces(&"😀".repeat(700));
        assert!(p.iter().all(|x| x.len() <= MOST_TEXT && clean_text(x.as_bytes()).is_some()));
        assert_eq!(p.concat(), "😀".repeat(700));
        let now = Instant::now();
        let mut d = Desk::new(all(), true);
        let n = (0..200).filter(|_| d.from_app(kind::TEXT, b"x", now).is_some()).count();
        assert_eq!(n, 64);
    }

    #[test]
    fn typing_with_the_clipboard_off_is_typing() {
        let t0 = Instant::now();
        let cut = Cut::default();
        let mut d = Desk::with_cut(all(), true, cut.clone());
        // On: a paste-sized piece goes
        let long = "x".repeat(500);
        assert!(d.from_app(kind::TEXT, long.as_bytes(), t0).is_some());
        cut.add(&[CLIPBOARD.to_string()]);
        let mut d = Desk::with_cut(all(), true, cut.clone());
        assert!(d.from_app(kind::TEXT, long.as_bytes(), t0).is_none());
        assert!(d.from_app(kind::TEXT, "x".repeat(MOST_TYPED + 1).as_bytes(), t0).is_none());
        // What input methods commit still fits: a Chinese phrase, a Hindi word
        // (letters and vowel signs), Arabic words, a Japanese phrase, accents
        for (i, typed) in ["我们今天下午去公园散步吧", "नमस्ते", "मुझे हिंदी पसंद है", "مرحبا بالعالم", "ありがとうございます", "crème brûlée"].iter().enumerate() {
            let now = t0 + std::time::Duration::from_secs(3 * (i as u64 + 1));
            assert!(d.from_app(kind::TEXT, typed.as_bytes(), now).is_some(), "{typed}");
        }
        // …and a long Chinese sentence of 32, once the burst is back
        let thirty_two = "我们今天下午去公园散步吧然后一起吃晚饭再看一场电影最后回家休息了";
        assert_eq!(thirty_two.chars().count(), 32);
        let later = t0 + std::time::Duration::from_secs(60);
        assert!(d.from_app(kind::TEXT, thirty_two.as_bytes(), later).is_some());
        // The pace: after the burst, about 16 letters a second
        let mut d = Desk::with_cut(all(), true, cut.clone());
        let mut went = 0;
        for ms in 0..2000u64 {
            let now = t0 + std::time::Duration::from_millis(ms);
            if d.from_app(kind::TEXT, b"ab", now).is_some() {
                went += 2;
            }
        }
        assert!((MOST_TYPED + 28..=MOST_TYPED + 34).contains(&went), "{went} letters in 2 s");
    }

    #[test]
    fn copies_only_when_agreed_well_made_and_not_too_often() {
        use crate::carry;
        let now = Instant::now();
        let text = carry::clip(1, carry::TEXT, b"hello");
        let mut d = Desk::new(Agreed::of(&json!(["text"]), OFFER), true);
        assert!(d.clip(&text, now).is_none(), "not agreed");
        assert!(!d.files() && !d.pictures());
        let mut d = Desk::new(all(), false);
        assert!(d.clip(&text, now).is_none(), "see only");
        assert!(!d.files() && !d.pictures());
        assert!(d.from_screen(from_screen::CLIP_SET, &[0, 0, 0, 1, 1]).is_none());
        let mut d = Desk::new(all(), true);
        assert!(d.files() && d.pictures());
        assert_eq!(d.clip(&text, now), Some((to_screen::CLIP, text.clone())));
        assert!(d.clip(&carry::clip(2, carry::PNG, b"no picture"), now).is_none());
        let n = (0..10).filter(|_| d.clip(&text, now).is_some()).count();
        assert_eq!(n, 3, "four at once");
        assert!(d.clip(&text, now + Duration::from_millis(1100)).is_some(), "then one a second");
        let (k, b) = d.from_screen(from_screen::CLIP_SET, &[0, 0, 0, 7, 1]).unwrap();
        assert_eq!(k, kind::CLIP_SET);
        assert_eq!(serde_json::from_slice::<serde_json::Value>(&b).unwrap(), json!({"n": 7, "ok": true}));
        assert!(d.from_screen(from_screen::CLIP_SET, &[0, 0, 7]).is_none());
        // The control stream's copies (every app) too: a few, then one a second
        let mut d = Desk::new(Agreed::of(&json!([]), OFFER), true);
        assert_eq!((0..10).filter(|_| d.clipboard(now)).count(), 4);
        assert!(d.clipboard(now + Duration::from_millis(1100)));
        assert!(!Desk::new(all(), false).clipboard(now), "see only");
    }

    #[test]
    fn power_only() {
        let now = Instant::now();
        let mut d = Desk::new(all(), true);
        assert_eq!(d.from_app(kind::ASK, br#"{"what":"power"}"#, now), Some((to_screen::ASK, vec![1])));
        assert!(d.from_app(kind::ASK, br#"{"what":"shell"}"#, now + Duration::from_secs(5)).is_none());
    }

    #[test]
    fn the_microphone_only_when_agreed_and_well_made() {
        let now = Instant::now();
        let mut d = Desk::new(all(), true);
        assert_eq!(d.from_app(kind::ASK, br#"{"what":"mic","on":true}"#, now), Some((to_screen::ASK, vec![ask::MIC_ON])));
        assert!(d.from_app(kind::ASK, br#"{"what":"mic","on":"yes"}"#, now).is_none());
        // many asks: held back, but off always goes
        let n = (0..10).filter(|_| d.from_app(kind::ASK, br#"{"what":"mic","on":true}"#, now).is_some()).count();
        assert!(n <= 4);
        assert_eq!(d.from_app(kind::ASK, br#"{"what":"mic","on":false}"#, now), Some((to_screen::ASK, vec![ask::MIC_OFF])));
        // an off goes once: more offs aren't passed on (they'd only keep the shell busy)
        assert!((0..100).all(|_| d.from_app(kind::ASK, br#"{"what":"mic","on":false}"#, now).is_none()));
        // the Zirah says it's on: an off goes again; it says off: none
        let _ = d.from_screen(from_screen::MIC, br#"{"on":true,"why":"asked"}"#);
        assert!(d.from_app(kind::ASK, br#"{"what":"mic","on":false}"#, now).is_some());
        let _ = d.from_screen(from_screen::MIC, br#"{"on":false,"why":"here"}"#);
        assert!(d.from_app(kind::ASK, br#"{"what":"mic","on":false}"#, now).is_none());
        let mut p = crate::sound::Packets::default();
        let dg = p.datagram(crate::sound::MIC, b"opus", true, 1200).unwrap();
        assert_eq!(d.mic_datagram(&dg, now), Some((to_screen::MIC, dg.to_vec())));
        assert!(d.mic_datagram(&dg[..5], now).is_none());
        let snd = p.datagram(crate::sound::SOUND, b"opus", false, 1200).unwrap();
        assert!(d.mic_datagram(&snd, now).is_none(), "not the microphone's kind");
        // see only, or not agreed: nothing
        let mut d = Desk::new(all(), false);
        assert!(d.mic_datagram(&dg, now).is_none());
        assert!(d.from_app(kind::ASK, br#"{"what":"mic","on":true}"#, now).is_none());
        assert!(!d.sound());
        let mut d = Desk::new(Agreed::of(&json!(["sound"]), OFFER), true);
        assert!(d.mic_datagram(&dg, now).is_none());
        assert!(d.from_app(kind::ASK, br#"{"what":"mic","on":true}"#, now).is_none());
        assert!(d.sound());
        // the state back: only true or false, and a known why
        let mut d = Desk::new(all(), true);
        let (k, b) = d.from_screen(from_screen::MIC, br#"{"on":true,"why":"<script>"}"#).unwrap();
        assert_eq!(k, kind::MIC);
        assert_eq!(serde_json::from_slice::<serde_json::Value>(&b).unwrap(), json!({"on": true, "why": "asked"}));
        assert!(d.from_screen(from_screen::MIC, br#"{"on":1}"#).is_none());
    }

    #[test]
    fn the_app_offers_what_its_page_can() {
        assert!(!offer_for(false, false).contains(&SOUND) && !offer_for(false, false).contains(&MIC));
        assert!(offer_for(true, false).contains(&SOUND) && !offer_for(true, false).contains(&MIC));
        assert_eq!(offer_for(true, true), OFFER);
    }

    #[test]
    fn the_answer_is_checked_too() {
        let mut d = Desk::new(all(), true);
        let (k, b) = d.from_screen(from_screen::LAYOUT_SET, br#"{"layout":"fr","variant":"mac","ok":true,"more":"x"}"#).unwrap();
        assert_eq!(k, kind::LAYOUT_SET);
        assert_eq!(serde_json::from_slice::<serde_json::Value>(&b).unwrap(), json!({"layout": "fr", "variant": "mac", "ok": true}));
        assert!(d.from_screen(from_screen::LAYOUT_SET, br#"{"layout":"<b>"}"#).is_none());
        let mut d = Desk::new(Agreed::default(), true);
        assert!(d.from_screen(from_screen::LAYOUT_SET, br#"{"layout":"fr"}"#).is_none());
    }

    #[test]
    fn the_rules_names_only() {
        assert_eq!(ruled(&json!(null)), Vec::<String>::new());
        assert_eq!(ruled(&json!("files")), Vec::<String>::new());
        assert_eq!(ruled(&json!(["mic", "teleport", 3, "files", "mic", "layout", "clipboard"])), ["clipboard", "files", "mic"]);
    }

    #[test]
    fn what_is_off_is_not_offered() {
        assert_eq!(offer_without(&[]), OFFER);
        let o = offer_without(&["files".into(), "print".into()]);
        assert!(!o.contains(&FILES) && !o.contains(&PRINT) && o.contains(&SEND) && o.contains(&PICTURES));
        let o = offer_without(&["clipboard".into()]);
        assert!(!o.contains(&PICTURES), "the clipboard off takes its pictures too");
        assert!(o.contains(&FILES) && o.contains(&LAYOUT));
        // (an app that named everything gets only what's offered)
        let a = Agreed::of(&json!(OFFER), &offer_without(&["sound".into(), "mic".into()]));
        assert!(!a.has(SOUND) && !a.has(MIC) && a.has(PRINT));
    }

    #[test]
    fn a_part_turned_off_goes_at_once() {
        let now = Instant::now();
        let mut d = Desk::new(Agreed::of(&json!(["files", "print", "mic", "pictures"]), OFFER), true);
        assert!(d.files() && d.print() && d.pictures() && d.copy_from_on());
        let cut = d.cut();
        // what it had is said (the clipboard always: every app has it); what it
        // never had (send, sound) isn't
        let newly = d.turn_off(&["files".into(), "send".into(), "sound".into(), "clipboard".into()]);
        assert_eq!(newly, ["files", "clipboard"]);
        assert!(!d.files() && !d.pictures() && !d.copy_from_on() && d.print());
        assert!(cut.off(FILES) && cut.off(PICTURES) && !cut.off(PRINT), "the carrying tasks see it too");
        assert!(!d.clipboard(now + std::time::Duration::from_secs(5)));
        assert!(d.clip(&crate::carry::clip(1, crate::carry::TEXT, b"hi"), now).is_none());
        assert_eq!(d.names(), ["mic", "print"]);
        // again: nothing new to say
        assert!(d.turn_off(&["files".into(), "clipboard".into()]).is_empty());
        // the microphone: its datagrams and asks stop
        let mut p = crate::sound::Packets::default();
        let dg = p.datagram(crate::sound::MIC, b"opus", true, 1200).unwrap();
        assert!(d.mic_datagram(&dg, now).is_some());
        assert_eq!(d.turn_off(&["mic".into()]), ["mic"]);
        assert!(d.mic_datagram(&dg, now).is_none());
        assert!(d.from_app(kind::ASK, br#"{"what":"mic","on":true}"#, now).is_none());
        // (only RULED's names are taken)
        assert!(d.turn_off(&["layout".into()]).is_empty());
    }

    #[test]
    fn never_from_one_zirah() {
        app_never_back(vec!["aaaa".into()]);
        let to_it = app_offer_to(Some("aaaa"));
        assert!(!to_it.contains(&PRINT) && !to_it.contains(&SEND) && to_it.contains(&FILES));
        let to_another = app_offer_to(Some("bbbb"));
        assert!(to_another.contains(&PRINT) && to_another.contains(&SEND));
        assert!(app_offer_to(None).contains(&SEND), "pairing: as it was");
        app_never_back(Vec::new());
        assert!(app_offer_to(Some("aaaa")).contains(&PRINT));
    }

    #[test]
    fn copying_each_way() {
        let t0 = Instant::now();
        let later = |s: u64| t0 + std::time::Duration::from_secs(s);
        let clip = crate::carry::clip(1, crate::carry::TEXT, b"hi");
        // From the Zirah off: copies from the app still come, none go to it
        let mut d = Desk::new(Agreed::of(&json!(["pictures", "text"]), OFFER), true);
        assert_eq!(d.turn_off(&[COPY_FROM.into()]), [COPY_FROM]);
        assert!(!d.copy_from_on() && !d.pictures());
        assert!(d.clipboard(later(1)) && d.pictures_in() && d.clip(&clip, later(2)).is_some());
        assert!(d.from_app(kind::TEXT, "x".repeat(200).as_bytes(), later(3)).is_some(), "typing is as it was");
        assert!(d.has(PICTURES), "still agreed: one way goes");
        // (and the Zirah's word on that copy goes back to the app, so its paste doesn't wait)
        let set = [7u8, 0, 0, 0, 1];
        assert_eq!(d.from_screen(crate::media::from_screen::CLIP_SET, &set).map(|(k, _)| k), Some(kind::CLIP_SET));
        // …then to the Zirah off too: both ways, which is the clipboard off,
        // said as such for an app before 0.9.14
        assert_eq!(d.turn_off(&[COPY_TO.into()]), [COPY_TO, CLIPBOARD]);
        assert!(!d.clipboard(later(5)) && !d.pictures_in() && d.clip(&clip, later(6)).is_none() && !d.has(PICTURES));
        assert!(d.from_app(kind::TEXT, "x".repeat(200).as_bytes(), later(7)).is_none());
        // To the Zirah off: copies made there still go to the app
        let mut d = Desk::new(Agreed::of(&json!(["pictures", "text"]), OFFER), true);
        assert_eq!(d.turn_off(&[COPY_TO.into()]), [COPY_TO]);
        assert!(d.copy_from_on() && d.pictures());
        assert!(!d.clipboard(later(1)) && !d.pictures_in() && d.clip(&clip, later(2)).is_none());
        assert!(d.from_screen(crate::media::from_screen::CLIP_SET, &[7, 0, 0, 0, 1]).is_none(), "no copy came, so no word on one");
        // (the paste by another road: capped, as with the clipboard off)
        assert!(d.from_app(kind::TEXT, "x".repeat(MOST_TYPED + 1).as_bytes(), later(3)).is_none());
        assert!(d.from_app(kind::TEXT, "typed".as_bytes(), later(4)).is_some());
        // The clipboard off is both ways
        let cut = Cut::default();
        cut.add(&[CLIPBOARD.into()]);
        assert!(cut.off(COPY_TO) && cut.off(COPY_FROM) && cut.off(PICTURES));
        // HELLO_BACK: one way off still offers pictures; both ways don't
        assert!(offer_without(&[COPY_FROM.into()]).contains(&PICTURES));
        assert!(!offer_without(&[COPY_FROM.into(), COPY_TO.into()]).contains(&PICTURES));
        assert_eq!(ruled(&json!(["copy-to", "copy", "copy-from"])), [COPY_FROM, COPY_TO]);
    }

    #[test]
    fn four_at_once_then_one_a_second() {
        let t0 = Instant::now();
        let ms = std::time::Duration::from_millis;
        let mut b = Bucket::new(4.0, 1.0);
        for _ in 0..4 {
            assert_eq!(b.wait(t0), ms(0));
            assert!(b.take(t0));
        }
        assert!(!b.take(t0));
        let w = b.wait(t0);
        assert!(w > ms(990) && w <= ms(1000), "{w:?}");
        assert!(!b.take(t0 + ms(500)));
        assert!(b.wait(t0 + ms(500)) <= ms(500));
        assert!(b.take(t0 + ms(1001)));
        assert!(!b.take(t0 + ms(1002)));
        // (a long quiet fills it again, never past four)
        let later = t0 + ms(60_000);
        assert!((0..4).all(|_| b.take(later)));
        assert!(!b.take(later));
    }
}
