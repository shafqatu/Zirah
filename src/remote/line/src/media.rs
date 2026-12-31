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
}

pub mod to_screen {
    /// u16: frames it may make now
    pub const CREDIT: u8 = 0x10;
    /// u32: kbit/s to aim for
    pub const RATE: u8 = 0x11;
    /// the app lost a frame: make the picture whole again
    pub const REFRESH: u8 = 0x12;
    /// u8: 0 sharper text, 1 smoother motion
    pub const MODE: u8 = 0x13;
    /// u16 width, u16 height (the app window's own pixels), u16 its scale in 120ths
    /// (CONTRACT.md "The app's window")
    pub const VIEW: u8 = 0x14;
    pub const KEY: u8 = 0x20;
    pub const POINTER: u8 = 0x21;
    pub const BUTTON: u8 = 0x22;
    pub const WHEEL: u8 = 0x23;
    pub const CLIPBOARD: u8 = 0x24;
    /// u8: 1 see and use, 0 see only
    pub const GO: u8 = 0x30;
    pub const STOP: u8 = 0x31;
}

/// The app's VIEW (JSON {"width", "height", "scale"}: its window in its own
/// pixels, its screen's scale) as the screen's program takes it: u16 width,
/// u16 height, u16 scale in 120ths. Nothing for one that can't be a window
/// (the screen's program makes a twin's size of it, view.h, within its own limits)
pub fn view(body: &[u8]) -> Option<Vec<u8>> {
    let v: serde_json::Value = serde_json::from_slice(body).ok()?;
    let side = |k: &str| v[k].as_u64().filter(|n| (1..=16384).contains(n)).map(|n| n as u16);
    let (w, h) = (side("width")?, side("height")?);
    let scale = v["scale"].as_f64().filter(|s| s.is_finite() && (0.25..=8.0).contains(s))?;
    let mut b = Vec::with_capacity(6);
    b.extend_from_slice(&w.to_be_bytes());
    b.extend_from_slice(&h.to_be_bytes());
    b.extend_from_slice(&((scale * 120.0).round() as u16).to_be_bytes());
    Some(b)
}

#[cfg(test)]
mod tests {
    use super::view;

    #[test]
    fn a_window_as_the_screen_takes_it() {
        assert_eq!(view(br#"{"width": 2880, "height": 1640, "scale": 2}"#), Some(vec![0x0b, 0x40, 0x06, 0x68, 0x00, 240]));
        assert_eq!(view(br#"{"width": 1500, "height": 900, "scale": 1.25}"#).map(|b| u16::from_be_bytes([b[4], b[5]])), Some(150));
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
