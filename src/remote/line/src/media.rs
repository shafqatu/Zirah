//! Between the line and the screen's program on the Zirah
//! (zirah-remote-desktop, C++; src/remotedesktop/media.h has the same
//! numbers): the wire.rs framing on a Unix stream socket the shell made.
pub mod from_screen {
    /// JSON {"width", "height", "encoder", "codec", "fps"}
    pub const HELLO: u8 = 0x01;
    /// u32 frame, u8 key, then what the app gets as the frame (CONTRACT.md "The picture")
    pub const FRAME: u8 = 0x02;
    /// the body of a TILES stream (u32 after, u16 count, the tiles)
    pub const TILES: u8 = 0x03;
    /// u16 width, u16 height: the screen's new size
    pub const SCREEN: u8 = 0x04;
    /// the clipboard's text (UTF-8)
    pub const CLIPBOARD: u8 = 0x05;
    /// u8 feed (one of the app's other windows, 1…3), then as FRAME
    pub const FEED_FRAME: u8 = 0x06;
    /// u8 feed, then as TILES
    pub const FEED_TILES: u8 = 0x07;
    /// u8 feed, u16 width, u16 height
    pub const FEED_SCREEN: u8 = 0x08;
    /// JSON {"screens": [{"width", "height"}, …], "shown": [screen of each feed, -1: none]}
    pub const SCREENS: u8 = 0x09;
    /// JSON {"layout", "variant", "ok"}: the layout it types with now (desk.rs)
    pub const LAYOUT_SET: u8 = 0x25;
    /// One Opus packet (20 ms) of the Zirah's sound (sound.rs)
    pub const SOUND: u8 = 0x26;
    /// JSON {"on", "why"}: the app's microphone on the Zirah, now (desk.rs)
    pub const MIC: u8 = 0x27;
    /// u8 what (carry::TEXT, carry::PNG), then a copy made on the Zirah
    /// (text also comes as CLIPBOARD; this is for pictures)
    pub const CLIP: u8 = 0x28;
    /// u32 n, u8 ok: the Zirah's clipboard holds the app's copy n now (carry.rs)
    pub const CLIP_SET: u8 = 0x29;
}

pub mod to_screen {
    /// JSON {"layout", "variant"}: type with the app computer's layout (desk.rs)
    pub const LAYOUT: u8 = 0x0a;
    /// UTF-8: text an input method composed on the app's computer
    pub const TEXT: u8 = 0x0b;
    /// u8: what the app asked (desk::ask): 1 the Zirah's lock and power menu, 2 its microphone on, 3 off
    pub const ASK: u8 = 0x0c;
    /// u8 1: the sound goes to the app (desk "sound", see and use)
    pub const SOUND: u8 = 0x0d;
    /// a MIC datagram from the app, as it came (sound.rs)
    pub const MIC: u8 = 0x0e;
    /// a CLIP from the app (carry.rs: u32 n, u8 what, the copy), checked
    pub const CLIP: u8 = 0x0f;
    /// u16: frames it may make now
    pub const CREDIT: u8 = 0x10;
    /// u32: kbit/s to aim for
    pub const RATE: u8 = 0x11;
    /// the app lost a frame: make the picture whole again [u8 feed]
    pub const REFRESH: u8 = 0x12;
    /// u8: 0 sharper text, 1 smoother motion
    pub const MODE: u8 = 0x13;
    /// u16 width, u16 height (the app window's own pixels), u16 its scale in 120ths
    /// [, u8 feed] (CONTRACT.md "The app's window")
    pub const VIEW: u8 = 0x14;
    /// u8 count, then the screen each feed shows (CONTRACT.md "Several screens")
    pub const SHOW: u8 = 0x15;
    pub const KEY: u8 = 0x20;
    pub const POINTER: u8 = 0x21;
    pub const BUTTON: u8 = 0x22;
    pub const WHEEL: u8 = 0x23;
    pub const CLIPBOARD: u8 = 0x24;
    /// u8: 1 see and use, 0 see only
    pub const GO: u8 = 0x30;
    pub const STOP: u8 = 0x31;
}

/// The most windows an app shows the Zirah's screens in at once (an encoder
/// each on the Zirah: src/remotedesktop/stream.h kMostFeeds)
pub const MOST_FEEDS: usize = 4;
/// The most screens told to the app (more is no Zirah)
const MOST_SCREENS: usize = 16;

fn feed_of(v: &serde_json::Value) -> Option<u8> {
    match v.get("feed") {
        None => Some(0),
        Some(f) => f.as_u64().filter(|&n| (n as usize) < MOST_FEEDS).map(|n| n as u8),
    }
}

/// The app's VIEW (JSON {"width", "height", "scale"[, "feed"]}: its window in
/// its own pixels, its screen's scale) as the screen's program takes it: u16
/// width, u16 height, u16 scale in 120ths, then the feed if it isn't the
/// app's own window. Nothing for one that can't be a window (the screen's
/// program makes a twin's size of it, view.h, within its own limits)
pub fn view(body: &[u8]) -> Option<Vec<u8>> {
    let v: serde_json::Value = serde_json::from_slice(body).ok()?;
    let side = |k: &str| v[k].as_u64().filter(|n| (1..=16384).contains(n)).map(|n| n as u16);
    let (w, h) = (side("width")?, side("height")?);
    let scale = v["scale"].as_f64().filter(|s| s.is_finite() && (0.25..=8.0).contains(s))?;
    let feed = feed_of(&v)?;
    let mut b = Vec::with_capacity(7);
    b.extend_from_slice(&w.to_be_bytes());
    b.extend_from_slice(&h.to_be_bytes());
    b.extend_from_slice(&((scale * 120.0).round() as u16).to_be_bytes());
    if feed > 0 {
        b.push(feed);
    }
    Some(b)
}

/// The app's SHOW (JSON {"feeds": [screen, …]}: the screen each of its windows
/// shows) as the screen's program takes it: u8 count, then each screen. One to
/// four windows, each its own screen (the screen's program checks they're there)
pub fn show(body: &[u8]) -> Option<Vec<u8>> {
    let v: serde_json::Value = serde_json::from_slice(body).ok()?;
    let feeds = v["feeds"].as_array()?;
    if feeds.is_empty() || feeds.len() > MOST_FEEDS {
        return None;
    }
    let mut b = vec![feeds.len() as u8];
    for f in feeds {
        let s = f.as_u64().filter(|&n| (n as usize) < MOST_SCREENS)? as u8;
        if b[1..].contains(&s) {
            return None;
        }
        b.push(s);
    }
    Some(b)
}

/// The screen's program's SCREENS as the app gets it: only the sizes, and which
/// screen each window shows (-1: none, that window closes)
pub fn screens(body: &[u8]) -> Option<serde_json::Value> {
    let v: serde_json::Value = serde_json::from_slice(body).ok()?;
    let list: Vec<serde_json::Value> = v["screens"]
        .as_array()?
        .iter()
        .take(MOST_SCREENS)
        .map(|s| serde_json::json!({"width": s["width"].as_u64().unwrap_or(0).min(16384), "height": s["height"].as_u64().unwrap_or(0).min(16384)}))
        .collect();
    let shown: Vec<i64> = v["shown"].as_array()?.iter().take(MOST_FEEDS).map(|s| s.as_i64().filter(|&n| n >= 0 && (n as usize) < list.len()).unwrap_or(-1)).collect();
    Some(serde_json::json!({"screens": list, "shown": shown}))
}

#[cfg(test)]
mod tests {
    use super::{screens, show, view};

    #[test]
    fn a_window_as_the_screen_takes_it() {
        assert_eq!(view(br#"{"width": 2880, "height": 1640, "scale": 2}"#), Some(vec![0x0b, 0x40, 0x06, 0x68, 0x00, 240]));
        assert_eq!(view(br#"{"width": 1500, "height": 900, "scale": 1.25}"#).map(|b| u16::from_be_bytes([b[4], b[5]])), Some(150));
    }

    #[test]
    fn a_window_of_the_apps_others() {
        assert_eq!(view(br#"{"width": 1920, "height": 1080, "scale": 1, "feed": 2}"#).map(|b| (b.len(), b[6])), Some((7, 2)));
        assert_eq!(view(br#"{"width": 1920, "height": 1080, "scale": 1, "feed": 0}"#).map(|b| b.len()), Some(6));
        assert_eq!(view(br#"{"width": 1920, "height": 1080, "scale": 1, "feed": 4}"#), None);
        assert_eq!(view(br#"{"width": 1920, "height": 1080, "scale": 1, "feed": "1"}"#), None);
    }

    #[test]
    fn the_screen_each_window_shows() {
        assert_eq!(show(br#"{"feeds": [1]}"#), Some(vec![1, 1]));
        assert_eq!(show(br#"{"feeds": [1, 0]}"#), Some(vec![2, 1, 0]));
        for bad in [&br#"{"feeds": []}"#[..], br#"{"feeds": [0, 0]}"#, br#"{"feeds": [0, 1, 2, 3, 4]}"#, br#"{"feeds": [16]}"#,
                    br#"{"feeds": [-1]}"#, br#"{"feeds": [1.5]}"#, br#"{"feeds": 1}"#, b"{}", b"not json"] {
            assert_eq!(show(bad), None, "{}", String::from_utf8_lossy(bad));
        }
    }

    #[test]
    fn the_screens_as_the_app_gets_them() {
        let s = screens(br#"{"screens": [{"width": 1920, "height": 1080, "name": "HEADLESS-2"}, {"width": 2560, "height": 1440}], "shown": [1, 0, 7]}"#).unwrap();
        assert_eq!(s, serde_json::json!({"screens": [{"width": 1920, "height": 1080}, {"width": 2560, "height": 1440}], "shown": [1, 0, -1]}));
        assert_eq!(screens(b"[]"), None);
    }

    #[test]
    fn nothing_for_what_cant_be_a_window() {
        for bad in [&br#"{"width": 0, "height": 900, "scale": 1}"#[..], br#"{"width": 99999, "height": 900, "scale": 1}"#,
                    br#"{"width": 1440, "height": 900}"#, br#"{"width": 1440, "height": 900, "scale": 0}"#,
                    br#"{"width": -5, "height": 900, "scale": 1}"#, br#"{"width": 1440.5, "height": 900, "scale": 1}"#, b"not json"] {
            assert_eq!(view(bad), None, "{}", String::from_utf8_lossy(bad));
        }
    }
}
