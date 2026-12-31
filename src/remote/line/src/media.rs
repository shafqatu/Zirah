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
    /// the app lost a frame: make the picture whole again
    pub const REFRESH: u8 = 0x12;
    /// u8: 0 sharper text, 1 smoother motion
    pub const MODE: u8 = 0x13;
    pub const KEY: u8 = 0x20;
    pub const POINTER: u8 = 0x21;
    pub const BUTTON: u8 = 0x22;
    pub const WHEEL: u8 = 0x23;
    pub const CLIPBOARD: u8 = 0x24;
    /// u8: 1 see and use, 0 see only
    pub const GO: u8 = 0x30;
    pub const STOP: u8 = 0x31;
}
