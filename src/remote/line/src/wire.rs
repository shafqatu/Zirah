//! Messages on a stream (CONTRACT.md, "Messages"): a 4-byte big-endian
//! length (of what follows), a kind byte, then its body: JSON for the
//! rare ones, a few fixed bytes for keys and the pointer.
use serde::de::DeserializeOwned;
use serde::Serialize;
use std::io;
use tokio::io::{AsyncRead, AsyncReadExt, AsyncWrite, AsyncWriteExt};

/// The longest message on the control stream (a hello is about 7 KB)
pub const MAX_CONTROL: usize = 64 * 1024;
/// The longest between the line and the screen's program: a key frame, or a
/// picture copied (carry.rs MOST_PICTURE) with what goes before it
pub const MAX_MEDIA: usize = 16 * 1024 * 1024 + 65536;

pub mod kind {
    // the app → the Zirah (control stream)
    pub const HELLO: u8 = 0x01;
    pub const PAIR_START: u8 = 0x10;
    pub const PAIR_CONFIRM: u8 = 0x12;
    /// Kept the pairing's knock secret KNOCK gave {} (CONTRACT.md "A knock of its own")
    pub const KNOCK_GOT: u8 = 0x16;
    pub const SIGN_IN: u8 = 0x20;
    /// Instead of the password, after a dropped line: {"key": hex, "leave": bool}
    pub const COME_BACK: u8 = 0x26;
    /// Got the newest COME_BACK_KEY {} (until then the one before still works)
    pub const COME_BACK_GOT: u8 = 0x28;
    /// The second step's six numbers {"code"}, after a SIGN_IN_RESULT with "next": "code"
    pub const CODE: u8 = 0x29;
    pub const KEY: u8 = 0x30;
    pub const POINTER: u8 = 0x31;
    pub const BUTTON: u8 = 0x32;
    pub const WHEEL: u8 = 0x33;
    pub const FEEDBACK: u8 = 0x40;
    pub const REFRESH: u8 = 0x41;
    pub const MODE: u8 = 0x42;
    /// JSON {"width", "height", "scale"[, "feed"]}: the app's window (only to a Zirah that offers "view")
    pub const VIEW: u8 = 0x43;
    /// JSON {"feeds": [screen, …]}: the screen each of the app's windows shows, by
    /// its place in SCREENS (only to a Zirah that offers "screens")
    pub const SHOW: u8 = 0x44;
    pub const CLIPBOARD: u8 = 0x50;
    pub const BYE: u8 = 0x7f;
    // the app → the Zirah, for work (desk.rs; only once both ends said so in HELLO)
    pub const LAYOUT: u8 = 0x34;
    pub const TEXT: u8 = 0x36;
    pub const ASK: u8 = 0x37;
    // the Zirah → the app (control stream)
    pub const HELLO_BACK: u8 = 0x02;
    pub const PAIR_ANSWER: u8 = 0x11;
    pub const PAIR_CONFIRMED: u8 = 0x13;
    pub const PAIR_DONE: u8 = 0x14;
    /// The pairing's knock secret {"secret": hex}, to an app that offers
    /// "knock": after HELLO_BACK while it knocks the old way, and after PAIR_DONE
    pub const KNOCK: u8 = 0x15;
    pub const SIGN_IN_RESULT: u8 = 0x21;
    pub const WAITING: u8 = 0x22;
    pub const GO: u8 = 0x23;
    pub const END: u8 = 0x24;
    /// Once in: a one-time key for coming back after a drop {"key": hex, "seconds"}
    pub const COME_BACK_KEY: u8 = 0x25;
    /// The answer to COME_BACK {"ok", "why"}; GO follows when ok
    pub const COME_BACK_RESULT: u8 = 0x27;
    /// Once in, and again when it changes: the session ends in this many seconds,
    /// the Zirah's limit {"in": n} ({"in": 0}: it doesn't end); then END "time-up"
    pub const ENDS: u8 = 0x2a;
    /// JSON {"off": [names]}: the Zirah's rules turned these parts off now
    /// (desk.rs RULED: "clipboard", "files", "send", "print", "sound", "mic"),
    /// for the rest of this connection (CONTRACT.md "Rules"); an older app
    /// skips it, and the Zirah stops them at its end all the same
    pub const TURNED_OFF: u8 = 0x2b;
    /// JSON {"screens": [{"width", "height"}, …], "shown": [screen of each window, -1: none]}
    pub const SCREENS: u8 = 0x45;
    /// JSON {"width", "height"[, "feed"]}: the picture's new size
    pub const SCREEN: u8 = 0x60;
    pub const STATS: u8 = 0x61;
    /// The pointer over a window's picture, to an app that offered "pointer"
    /// (media::pointer_look; CONTRACT.md "One pointer"): not JSON, its bytes
    pub const POINTER_LOOK: u8 = 0x62;
    // the Zirah → the app, for work
    pub const LAYOUT_SET: u8 = 0x35;
    /// JSON {"on", "why"}: the microphone on the Zirah, now (desk "mic")
    pub const MIC: u8 = 0x38;
    /// JSON {"n", "ok"}: the Zirah's clipboard holds the app's copy n now
    /// (desk "pictures"; carry.rs)
    pub const CLIP_SET: u8 = 0x39;
    /// JSON {"n", "ok", "why"?}: the app's file n is in the Zirah's Downloads,
    /// or why not (desk "files"; carry.rs)
    pub const FILE_GOT: u8 = 0x3a;
    // the app → the Zirah, for work: its word on what the Zirah sent it
    /// JSON {"n", "ok", "why"?}: pages printed on the Zirah (PRINT n) are on
    /// this computer and its print window opened, or why not (desk "print")
    pub const PRINT_GOT: u8 = 0x3b;
    /// JSON {"n", "ok", "why"?}: a file sent from the Zirah (SEND n) is in
    /// this computer's Downloads, or why not (desk "send")
    pub const SEND_GOT: u8 = 0x3c;
    // the Zirah → the app (one stream each): exact tiles
    pub const TILES: u8 = 0x70;
    /// u8 feed (one of the app's other windows), then as TILES
    pub const FEED_TILES: u8 = 0x71;
    // either way, for work (one stream each; carry.rs): a copy on a clipboard
    pub const CLIP: u8 = 0x77;
    // the app → the Zirah, for work (one stream each; carry.rs): a dropped file
    pub const FILE: u8 = 0x78;
    // the Zirah → the app, for work (one stream each; carry.rs): pages printed
    // on the Zirah, as a PDF (desk "print"), and a file sent from its Files
    // (desk "send")
    pub const PRINT: u8 = 0x79;
    pub const SEND: u8 = 0x7a;
}

/// What this side can do beyond protocol 1, said in HELLO and HELLO_BACK
/// ("offers"), the app's and the Zirah's alike, so an older app or Zirah
/// (remote-v0.1.0, Zirah 0.9.12) goes on as before:
///   - "come-back", "second-step": used only when both sides offer them
///     (CONTRACT.md "Coming back", "A second step");
///   - "view": the app may tell its window's size and scale (VIEW,
///     CONTRACT.md "The app's window"), only to a Zirah that offers it;
///   - "screens": it hears of the Zirah's screens (SCREENS) and may show
///     another, or more at once in more windows (SHOW, CONTRACT.md "Several
///     screens"), only with a Zirah that offers it;
///   - "pointer": the app shows the Zirah's pointer as its own, in the shape
///     the Zirah says (POINTER_LOOK, CONTRACT.md "One pointer"), so the
///     Zirah leaves it out of the pictures; an app that doesn't offer it
///     gets it drawn in them, as before;
///   - "knock" (0.1.2): the app takes a knock secret of its own (KNOCK), the
///     Zirah gives one (CONTRACT.md "A knock of its own");
///   - "service-away": the app reads END "service-away" as a dropped line and
///     comes back with its key (the Zirah's security service starting again,
///     CONTRACT.md "Coming back"); to an app that doesn't offer it the Zirah
///     says nothing and just closes, which it reads as a dropped line too.
/// What's for work has a list of its own, HELLO's "desk" (desk.rs)
pub const OFFERS: &[&str] = &["come-back", "second-step", "view", "screens", "pointer", "knock", "service-away"];

/// The offers both sides make: the other side's list, kept to the ones known here
pub fn offered(theirs: &serde_json::Value) -> Vec<String> {
    let Some(list) = theirs.as_array() else { return Vec::new() };
    let mut out: Vec<String> = Vec::new();
    for v in list.iter().take(32) {
        if let Some(t) = v.as_str() {
            if OFFERS.contains(&t) && !out.iter().any(|o| o == t) {
                out.push(t.to_string());
            }
        }
    }
    out
}

pub async fn write<W: AsyncWrite + Unpin>(w: &mut W, kind: u8, body: &[u8]) -> io::Result<()> {
    let len = u32::try_from(body.len() + 1).map_err(|_| io::Error::new(io::ErrorKind::InvalidInput, "too long"))?;
    let mut head = [0u8; 5];
    head[..4].copy_from_slice(&len.to_be_bytes());
    head[4] = kind;
    w.write_all(&head).await?;
    w.write_all(body).await?;
    Ok(())
}

pub async fn write_json<W: AsyncWrite + Unpin, T: Serialize>(w: &mut W, kind: u8, body: &T) -> io::Result<()> {
    let text = serde_json::to_vec(body).map_err(|e| io::Error::new(io::ErrorKind::InvalidInput, e))?;
    write(w, kind, &text).await
}

/// The next message; None at the stream's clean end
pub async fn read<R: AsyncRead + Unpin>(r: &mut R, max: usize) -> io::Result<Option<(u8, Vec<u8>)>> {
    let mut len = [0u8; 4];
    match r.read_exact(&mut len).await {
        Ok(_) => {}
        Err(e) if e.kind() == io::ErrorKind::UnexpectedEof => return Ok(None),
        Err(e) => return Err(e),
    }
    let len = u32::from_be_bytes(len) as usize;
    if len == 0 || len > max {
        return Err(io::Error::new(io::ErrorKind::InvalidData, "a message of a size that can't be"));
    }
    let mut buf = vec![0u8; len];
    r.read_exact(&mut buf).await?;
    let kind = buf[0];
    buf.remove(0);
    Ok(Some((kind, buf)))
}

pub fn json<T: DeserializeOwned>(body: &[u8]) -> io::Result<T> {
    serde_json::from_slice(body).map_err(|e| io::Error::new(io::ErrorKind::InvalidData, e))
}

// ---- Fixed-size bodies --------------------------------------------------------------

pub fn u16_at(b: &[u8], at: usize) -> u16 {
    b.get(at..at + 2).map(|s| u16::from_be_bytes([s[0], s[1]])).unwrap_or(0)
}
pub fn i16_at(b: &[u8], at: usize) -> i16 {
    u16_at(b, at) as i16
}
pub fn u32_at(b: &[u8], at: usize) -> u32 {
    b.get(at..at + 4).map(|s| u32::from_be_bytes([s[0], s[1], s[2], s[3]])).unwrap_or(0)
}
pub fn i32_at(b: &[u8], at: usize) -> i32 {
    u32_at(b, at) as i32
}

/// A key: Linux's own key code (linux/input-event-codes.h), down or up
pub fn key(code: u16, down: bool) -> Vec<u8> {
    let mut v = code.to_be_bytes().to_vec();
    v.push(down as u8);
    v
}
/// The pointer, where it is on the Zirah's screen (its own pixels)
pub fn pointer(x: i32, y: i32) -> Vec<u8> {
    let mut v = x.to_be_bytes().to_vec();
    v.extend_from_slice(&y.to_be_bytes());
    v
}
/// The same in one of the app's other windows (feed 1…3: the screen it shows)
pub fn pointer_on(feed: u8, x: i32, y: i32) -> Vec<u8> {
    let mut v = pointer(x, y);
    if feed > 0 {
        v.push(feed);
    }
    v
}
/// A button: 1 left, 2 middle, 3 right, 8 back, 9 forward
pub fn button(b: u8, down: bool) -> Vec<u8> {
    vec![b, down as u8]
}
/// The wheel, in 120ths of a notch (+ is down and right)
pub fn wheel(dx: i16, dy: i16) -> Vec<u8> {
    let mut v = dx.to_be_bytes().to_vec();
    v.extend_from_slice(&dy.to_be_bytes());
    v
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn only_known_offers_count_once() {
        // An older side says nothing: nothing is used
        assert!(offered(&serde_json::Value::Null).is_empty());
        assert!(offered(&serde_json::json!("come-back")).is_empty());
        // What this side doesn't know is left out; twice is once
        let v = offered(&serde_json::json!(["come-back", "teleport", "come-back", 7]));
        assert_eq!(v, vec!["come-back".to_string()]);
        // Each side's whole list is kept: one list for both (the doors', screens')
        assert_eq!(offered(&serde_json::json!(OFFERS)), OFFERS);
        for o in ["come-back", "second-step", "view", "screens", "service-away"] {
            assert!(OFFERS.contains(&o), "{o} offered");
        }
        // A long list is read only so far
        let mut many: Vec<serde_json::Value> = (0..40).map(|i| serde_json::json!(format!("x{i}"))).collect();
        many.push(serde_json::json!("come-back"));
        assert!(offered(&serde_json::Value::Array(many)).is_empty());
    }
}
