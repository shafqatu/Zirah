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
    /// The pointer over a window's picture (pointer_look below), for an app
    /// that shows it as its own (CONTRACT.md "One pointer")
    pub const POINTER_LOOK: u8 = 0x2a;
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
    /// u8: 1 see and use, 0 see only; u8 1: the app shows the pointer as its own
    /// (it offered "pointer"), so the pictures may go without it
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

/// The biggest pointer picture that goes (its PNG); the pointer at most this
/// many of the screen's pixels wide and high
pub const MOST_POINTER_PNG: usize = 48 << 10;
const MOST_POINTER_SIDE: u16 = 512;
/// 8×, in 120ths
const MOST_POINTER_SCALE: u16 = 960;

/// Whether a POINTER_LOOK is one, as it goes to the app (the door's check,
/// and the app's again): u8 feed (a window there is), u8 what, then
///   0 none: no pointer on that screen, or the app under it hid it
///   1 its shape: u16 width, u16 height, u16 hot spot x, y, in the screen's
///     pixels (inside it), u16 the screen's scale in 120ths (120: 1×, 240:
///     2×; the app shows the pointer no smaller than that screen does), then
///     a PNG or nothing (the app's own arrow then)
///   2 drawn: the pictures have it drawn in, the app shows none of its own
///   3 elsewhere: u16 x, y: the Zirah's pointer isn't where the app put it
///   4 here: it is again
pub fn pointer_look(body: &[u8]) -> bool {
    const PNG: &[u8] = b"\x89PNG\r\n\x1a\n";
    if body.len() < 2 || body[0] as usize >= MOST_FEEDS {
        return false;
    }
    let u16_at = |i: usize| u16::from_be_bytes([body[i], body[i + 1]]);
    match body[1] {
        0 | 2 | 4 => body.len() == 2,
        1 if body.len() >= 12 => {
            let (w, h, x, y, scale) = (u16_at(2), u16_at(4), u16_at(6), u16_at(8), u16_at(10));
            let png = &body[12..];
            (1..=MOST_POINTER_SIDE).contains(&w) && (1..=MOST_POINTER_SIDE).contains(&h) && x < w && y < h
                && (60..=MOST_POINTER_SCALE).contains(&scale)
                && png.len() <= MOST_POINTER_PNG && (png.is_empty() || png.starts_with(PNG))
        }
        3 => body.len() == 6,
        _ => false,
    }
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
    use super::{pointer_look, screens, show, view, MOST_POINTER_PNG};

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
    fn the_pointer_as_the_app_gets_it() {
        let shape = |w: u16, h: u16, x: u16, y: u16, png: &[u8]| {
            let mut b = vec![0u8, 1];
            for n in [w, h, x, y, 240] {
                b.extend_from_slice(&n.to_be_bytes());
            }
            b.extend_from_slice(png);
            b
        };
        let png = b"\x89PNG\r\n\x1a\n and the rest";
        assert!(pointer_look(&shape(24, 24, 4, 2, png)));
        assert!(pointer_look(&shape(48, 48, 0, 0, b"")));   // (the app's own arrow)
        assert!(pointer_look(&[0, 0]) && pointer_look(&[3, 2]) && pointer_look(&[1, 4]));
        assert!(pointer_look(&[0, 3, 0x07, 0x80, 0x04, 0x38]));
        for bad in [&[][..], &[0], &[4, 0], &[0, 5], &[0, 0, 0], &[0, 3, 1, 2], &[0, 1, 0, 24, 0, 24, 0, 4], &[0, 1, 0, 24, 0, 24, 0, 4, 0, 2]] {
            assert!(!pointer_look(bad), "{bad:?}");
        }
        assert!(!pointer_look(&shape(24, 24, 24, 2, png)), "its hot spot outside it");
        assert!(!pointer_look(&shape(0, 24, 0, 0, png)));
        assert!(!pointer_look(&shape(513, 24, 0, 0, png)));
        assert!(!pointer_look(&shape(24, 24, 4, 2, b"GIF89a")), "a PNG or nothing");
        let mut no_scale = shape(24, 24, 4, 2, png);
        no_scale[10..12].copy_from_slice(&0u16.to_be_bytes());
        assert!(!pointer_look(&no_scale), "a scale");
        let mut big = png.to_vec();
        big.resize(MOST_POINTER_PNG + 1, 0);
        assert!(!pointer_look(&shape(24, 24, 4, 2, &big)));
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
