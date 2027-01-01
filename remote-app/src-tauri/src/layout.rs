// The layout this computer types with, as XKB names it (the Zirah has the
// same layouts): while connected, the Zirah types with it (CONTRACT.md "For
// work", LAYOUT), so the letters on these keys are the letters there.
//
//   macOS    the keyboard layout under the input source (Text Input Source
//            Services: com.apple.keylayout.French), read on the main thread
//   Windows  the window's keyboard layout (its KLID, 0000040C), main thread
//   Linux    Zirah's own setting when this is a Zirah, else GNOME's input
//            sources, else setxkbmap, else /etc/default/keyboard
//
// A layout without a match here: None, and the Zirah keeps its own.

#[derive(Debug, Clone, PartialEq, Eq)]
pub struct Layout {
    pub layout: String,
    pub variant: String,
    /// In words, for the bar ("French (Macintosh)")
    pub name: String,
}

fn of(layout: &str, variant: &str, name: &str) -> Layout {
    Layout { layout: layout.into(), variant: variant.into(), name: name.into() }
}

/// What the line takes (src/remote/line/src/desk.rs)
fn fits(l: &Layout) -> bool {
    line::desk::xkb_name(&l.layout, 32, false) && line::desk::xkb_name(&l.variant, 48, true)
}

/// A Mac's keyboard layout (its input source id, com.apple.keylayout.X)
#[allow(dead_code)] // (each system reads its own; the tests read them all)
pub fn from_mac(id: &str, name: &str) -> Option<Layout> {
    let key = id.strip_prefix("com.apple.keylayout.")?;
    let (l, v) = match key {
        "US" | "ABC" | "USExtended" | "Australian" | "Canadian" | "ABC-India" | "Irish" | "Hawaiian" => ("us", "mac"),
        "USInternational-PC" | "ABC-QWERTZ" => ("us", "intl"),
        "British" | "ABC-ExtendedUK" => ("gb", "mac"),
        "British-PC" => ("gb", ""),
        "Dvorak" => ("us", "dvorak-mac"),
        "Dvorak-Left" => ("us", "dvorak-l"),
        "Dvorak-Right" => ("us", "dvorak-r"),
        "DVORAK-QWERTYCMD" => ("us", "dvorak-mac"),
        "Colemak" => ("us", "colemak"),
        "French" | "French-numerical" | "ABC-AZERTY" => ("fr", "mac"),
        "French-PC" => ("fr", ""),
        "Belgian" => ("be", ""),
        "SwissFrench" => ("ch", "fr_mac"),
        "SwissGerman" => ("ch", "de_mac"),
        "German" => ("de", "mac"),
        "German-DIN-2137" => ("de", ""),
        "Austrian" => ("at", "mac"),
        "Spanish" | "Spanish-ISO" => ("es", "mac"),
        "LatinAmerican" => ("latam", ""),
        "Italian" | "Italian-Pro" => ("it", "mac"),
        "Portuguese" => ("pt", "mac"),
        "Brazilian" | "Brazilian-ABNT2" | "Brazilian-Pro" => ("br", ""),
        "Danish" => ("dk", "mac"),
        "Norwegian" | "NorwegianExtended" | "NorwegianSami-PC" => ("no", "mac"),
        "Swedish" | "Swedish-Pro" => ("se", "mac"),
        "Finnish" | "FinnishExtended" | "FinnishSami-PC" => ("fi", "mac"),
        "Icelandic" => ("is", "mac"),
        "Dutch" => ("nl", "mac"),
        "Polish" | "PolishPro" => ("pl", ""),
        "Czech" => ("cz", ""),
        "Czech-QWERTY" => ("cz", "qwerty-mac"),
        "Slovak" => ("sk", ""),
        "Slovak-QWERTY" => ("sk", "qwerty"),
        "Hungarian" | "Hungarian-QWERTY" => ("hu", ""),
        "Romanian" | "Romanian-Standard" => ("ro", "std"),
        "Croatian" | "Croatian-PC" => ("hr", ""),
        "Slovenian" => ("si", ""),
        "Estonian" => ("ee", ""),
        "Latvian" => ("lv", ""),
        "Lithuanian" => ("lt", ""),
        "Turkish-QWERTY-PC" | "Turkish-QWERTY" | "Turkish-Standard" => ("tr", ""),
        "Turkish" => ("tr", "f"),
        "Russian" => ("ru", "mac"),
        "RussianWin" | "Russian-Phonetic" => ("ru", ""),
        "Ukrainian" => ("ua", "macOS"),
        "Ukrainian-PC" => ("ua", ""),
        "Greek" | "GreekPolytonic" => ("gr", ""),
        "Hebrew" | "Hebrew-PC" => ("il", ""),
        "Hebrew-QWERTY" => ("il", "phonetic"),
        "Arabic" | "Arabic-QWERTY" | "ArabicPC" => ("ara", "mac"),
        "Persian" | "Persian-ISIRI2901" => ("ir", ""),
        "Afghan-Pashto" | "Pashto" => ("af", "ps"),
        "Urdu" => ("pk", ""),
        "Devanagari-QWERTY" | "Hindi" => ("in", "hin-kagapa"),
        "Vietnamese" => ("vn", ""),
        "Kana" | "JIS" => ("jp", "mac"),
        _ => return None,
    };
    Some(of(l, v, if name.trim().is_empty() { key } else { name.trim() })).filter(fits)
}

/// A Windows keyboard layout id (KLID, eight hex digits)
#[allow(dead_code)] // (each system reads its own; the tests read them all)
pub fn from_windows(klid: &str) -> Option<Layout> {
    let (l, v, name) = match klid.to_ascii_uppercase().as_str() {
        "00000409" | "00000421" | "0000043E" | "00000464" | "00000441" | "00000436" | "00000804" | "00000404" | "00000412" | "00001009" => ("us", "", "US"),
        "00020409" => ("us", "intl", "United States-International"),
        "00010409" => ("us", "dvorak", "United States-Dvorak"),
        "00030409" => ("us", "dvorak-l", "Dvorak left hand"),
        "00040409" => ("us", "dvorak-r", "Dvorak right hand"),
        "00000809" => ("gb", "", "United Kingdom"),
        "00000452" => ("gb", "intl", "United Kingdom Extended"),
        "00001809" => ("ie", "", "Irish"),
        "0000040C" => ("fr", "", "French"),
        "0000080C" => ("be", "", "Belgian French"),
        "00000813" => ("be", "", "Belgian (Period)"),
        "0000100C" => ("ch", "fr", "Swiss French"),
        "00000807" => ("ch", "", "Swiss German"),
        "00000407" => ("de", "", "German"),
        "00000C07" => ("at", "", "German (Austria)"),
        "0000040A" => ("es", "winkeys", "Spanish"),
        "0000080A" => ("latam", "", "Latin American"),
        "00000410" => ("it", "winkeys", "Italian"),
        "00000816" => ("pt", "", "Portuguese"),
        "00000416" | "00010416" => ("br", "", "Portuguese (Brazil ABNT)"),
        "0000041D" => ("se", "", "Swedish"),
        "00000414" => ("no", "winkeys", "Norwegian"),
        "00000406" => ("dk", "", "Danish"),
        "0000040B" => ("fi", "", "Finnish"),
        "0000040F" => ("is", "", "Icelandic"),
        "00000413" => ("nl", "", "Dutch"),
        "00000415" => ("pl", "qwertz", "Polish (214)"),
        "00010415" => ("pl", "", "Polish (Programmers)"),
        "00000405" => ("cz", "", "Czech"),
        "00010405" => ("cz", "qwerty", "Czech (QWERTY)"),
        "0000041B" => ("sk", "", "Slovak"),
        "0001041B" => ("sk", "qwerty", "Slovak (QWERTY)"),
        "0000040E" => ("hu", "", "Hungarian"),
        "00000418" | "00010418" => ("ro", "winkeys", "Romanian"),
        "0000041A" => ("hr", "", "Croatian"),
        "00000424" => ("si", "", "Slovenian"),
        "00000425" => ("ee", "", "Estonian"),
        "00000426" | "00010426" => ("lv", "", "Latvian"),
        "00000427" | "00010427" => ("lt", "", "Lithuanian"),
        "0000041F" => ("tr", "", "Turkish Q"),
        "0001041F" => ("tr", "f", "Turkish F"),
        "00000419" => ("ru", "winkeys", "Russian"),
        "00000422" | "00020422" => ("ua", "winkeys", "Ukrainian"),
        "00000408" => ("gr", "", "Greek"),
        "0000040D" | "0002040D" => ("il", "", "Hebrew"),
        "00000401" | "00010401" => ("ara", "", "Arabic"),
        "00000429" => ("ir", "winkeys", "Persian"),
        "00000463" => ("af", "ps", "Pashto"),
        "00000420" => ("pk", "", "Urdu"),
        "00010439" | "00000439" => ("in", "", "Hindi"),
        "0000042A" => ("vn", "", "Vietnamese"),
        "00000411" => ("jp", "", "Japanese"),
        "00011009" => ("ca", "multix", "Canadian Multilingual Standard"),
        "00000C0C" => ("ca", "fr-legacy", "Canadian French (Legacy)"),
        _ => return None,
    };
    Some(of(l, v, name)).filter(fits)
}

/// XKB's own way of writing one ("fr+oss", "us(dvorak)", "de:nodeadkeys"):
/// the first layout of a list
#[allow(dead_code)] // (each system reads its own; the tests read them all)
pub fn from_xkb(text: &str) -> Option<Layout> {
    let first = text.split(',').next()?.trim();
    let (l, v) = if let Some((l, v)) = first.split_once('+') {
        (l, v)
    } else if let Some((l, v)) = first.strip_suffix(')').and_then(|f| f.split_once('(')) {
        (l, v)
    } else if let Some((l, v)) = first.split_once(':') {
        (l, v)
    } else {
        (first, "")
    };
    let l = of(l.trim(), v.trim(), "");
    let name = if l.variant.is_empty() { l.layout.clone() } else { format!("{} ({})", l.layout, l.variant) };
    Some(Layout { name, ..l }).filter(fits)
}

/// GNOME's input sources: "[('xkb', 'fr+oss'), ('ibus', 'mozc-jp')]"; the
/// first keyboard layout (in mru-sources, the one used now)
#[allow(dead_code)] // (each system reads its own; the tests read them all)
pub fn from_gnome(text: &str) -> Option<Layout> {
    let mut rest = text;
    while let Some(i) = rest.find("('xkb', '") {
        rest = &rest[i + 9..];
        let end = rest.find('\'')?;
        if let Some(l) = from_xkb(&rest[..end]) {
            return Some(l);
        }
    }
    None
}

/// /etc/default/keyboard's XKBLAYOUT and XKBVARIANT
#[allow(dead_code)] // (each system reads its own; the tests read them all)
pub fn from_debian(text: &str) -> Option<Layout> {
    let get = |k: &str| {
        text.lines().find_map(|line| line.trim().strip_prefix(k).and_then(|r| r.strip_prefix('='))).map(|v| v.trim().trim_matches('"').to_string())
    };
    let layout = get("XKBLAYOUT")?;
    let variant = get("XKBVARIANT").unwrap_or_default();
    let first_l = layout.split(',').next().unwrap_or("").trim().to_string();
    let first_v = variant.split(',').next().unwrap_or("").trim().to_string();
    from_xkb(&if first_v.is_empty() { first_l } else { format!("{first_l}+{first_v}") })
}

/// setxkbmap -query's "layout:" and "variant:" lines
#[allow(dead_code)] // (each system reads its own; the tests read them all)
pub fn from_setxkbmap(text: &str) -> Option<Layout> {
    let get = |k: &str| text.lines().find_map(|l| l.strip_prefix(k)).map(|v| v.trim().to_string());
    let layout = get("layout:")?;
    let variant = get("variant:").unwrap_or_default();
    let l = layout.split(',').next().unwrap_or("").to_string();
    let v = variant.split(',').next().unwrap_or("").to_string();
    from_xkb(&if v.is_empty() { l } else { format!("{l}+{v}") })
}

/// A Mac's keys that type characters: its virtual key code (Carbon's kVK_…)
/// and the place WebKit gives it (KeyboardEvent.code). The section key left of
/// 1 and the one left of Z swap places on some ISO keyboards, so each of those
/// two places takes what either key types (typed() below).
#[allow(dead_code)] // (macOS reads it; the tests read it everywhere)
pub const MAC_PLACES: &[(u16, &str)] = &[
    (0x00, "KeyA"), (0x01, "KeyS"), (0x02, "KeyD"), (0x03, "KeyF"), (0x04, "KeyH"), (0x05, "KeyG"), (0x06, "KeyZ"), (0x07, "KeyX"),
    (0x08, "KeyC"), (0x09, "KeyV"), (0x0A, "IntlBackslash"), (0x0B, "KeyB"), (0x0C, "KeyQ"), (0x0D, "KeyW"), (0x0E, "KeyE"), (0x0F, "KeyR"),
    (0x10, "KeyY"), (0x11, "KeyT"), (0x12, "Digit1"), (0x13, "Digit2"), (0x14, "Digit3"), (0x15, "Digit4"), (0x16, "Digit6"), (0x17, "Digit5"),
    (0x18, "Equal"), (0x19, "Digit9"), (0x1A, "Digit7"), (0x1B, "Minus"), (0x1C, "Digit8"), (0x1D, "Digit0"), (0x1E, "BracketRight"), (0x1F, "KeyO"),
    (0x20, "KeyU"), (0x21, "BracketLeft"), (0x22, "KeyI"), (0x23, "KeyP"), (0x25, "KeyL"), (0x26, "KeyJ"), (0x27, "Quote"), (0x28, "KeyK"),
    (0x29, "Semicolon"), (0x2A, "Backslash"), (0x2B, "Comma"), (0x2C, "Slash"), (0x2D, "KeyN"), (0x2E, "KeyM"), (0x2F, "Period"), (0x31, "Space"),
    (0x32, "Backquote"), (0x41, "NumpadDecimal"), (0x43, "NumpadMultiply"), (0x45, "NumpadAdd"), (0x4B, "NumpadDivide"), (0x4E, "NumpadSubtract"),
    (0x51, "NumpadEqual"), (0x52, "Numpad0"), (0x53, "Numpad1"), (0x54, "Numpad2"), (0x55, "Numpad3"), (0x56, "Numpad4"), (0x57, "Numpad5"),
    (0x58, "Numpad6"), (0x59, "Numpad7"), (0x5B, "Numpad8"), (0x5C, "Numpad9"), (0x5D, "IntlYen"), (0x5E, "IntlRo"), (0x5F, "NumpadComma"),
];

/// What each of the keys above types on this computer's layout now, by its
/// place: four, with nothing, Shift, Option and Shift+Option held ("" where it
/// types nothing; a dead key as the accent it puts), eight for the two places
/// that swap (either key's four). The page sends a key event whose characters
/// aren't its key's (a program typing: key code 0, the A key, with "j") as
/// those characters (keys.js stands()). macOS only, on the window's thread;
/// None elsewhere, or for a layout without keys of its own (an input method's
/// is its layout's).
pub fn typed() -> Option<std::collections::HashMap<&'static str, Vec<String>>> {
    #[cfg(target_os = "macos")]
    {
        let mut t = mac::typed()?;
        // (the two keys that swap on ISO keyboards: either place takes both)
        let both: Vec<String> = ["IntlBackslash", "Backquote"].iter().flat_map(|p| t.get(p).cloned().unwrap_or_else(|| vec![String::new(); 4])).collect();
        for p in ["IntlBackslash", "Backquote"] {
            t.insert(p, both.clone());
        }
        Some(t)
    }
    #[cfg(not(target_os = "macos"))]
    {
        None
    }
}

/// This computer's layout now. macOS and Windows: call on the window's thread.
pub fn current() -> Option<Layout> {
    #[cfg(target_os = "macos")]
    {
        mac::current()
    }
    #[cfg(windows)]
    {
        win::current()
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        linux::current()
    }
}

#[cfg(target_os = "macos")]
mod mac {
    use std::ffi::{c_char, c_void, CStr};

    type CFStringRef = *const c_void;
    #[link(name = "Carbon", kind = "framework")]
    extern "C" {
        fn TISCopyCurrentKeyboardLayoutInputSource() -> *mut c_void;
        fn TISGetInputSourceProperty(source: *mut c_void, key: CFStringRef) -> *const c_void;
        static kTISPropertyInputSourceID: CFStringRef;
        static kTISPropertyLocalizedName: CFStringRef;
        static kTISPropertyUnicodeKeyLayoutData: CFStringRef;
        fn LMGetKbdType() -> u8;
        #[allow(clippy::too_many_arguments)]
        fn UCKeyTranslate(
            layout: *const c_void,
            key: u16,
            action: u16,
            modifiers: u32,
            keyboard: u32,
            options: u32,
            dead: *mut u32,
            most: usize,
            length: *mut usize,
            chars: *mut u16,
        ) -> i32;
    }
    #[link(name = "CoreFoundation", kind = "framework")]
    extern "C" {
        fn CFRelease(cf: *const c_void);
        fn CFStringGetCString(s: CFStringRef, buffer: *mut c_char, size: isize, encoding: u32) -> u8;
        fn CFDataGetBytePtr(data: *const c_void) -> *const u8;
    }
    const UTF8: u32 = 0x0800_0100;

    pub fn typed() -> Option<std::collections::HashMap<&'static str, Vec<String>>> {
        // (Carbon's modifier bits, shifted down a byte: shiftKey, optionKey)
        const LEVELS: [u32; 4] = [0, 0x02, 0x08, 0x0A];
        const DOWN: u16 = 0; // kUCKeyActionDown
        const NO_DEAD_KEYS: u32 = 1; // kUCKeyTranslateNoDeadKeysMask
        // SAFETY: Text Input Source Services on the main thread (the caller's
        // promise); the layout data belongs to the input source, used while
        // the copy is held and released after
        unsafe {
            let src = TISCopyCurrentKeyboardLayoutInputSource();
            if src.is_null() {
                return None;
            }
            let data = TISGetInputSourceProperty(src, kTISPropertyUnicodeKeyLayoutData);
            let layout = if data.is_null() { std::ptr::null() } else { CFDataGetBytePtr(data) };
            if layout.is_null() {
                CFRelease(src);
                return None;
            }
            let kind = LMGetKbdType() as u32;
            let mut out = std::collections::HashMap::new();
            for &(vk, place) in super::MAC_PLACES {
                let mut all = Vec::with_capacity(LEVELS.len());
                for m in LEVELS {
                    let (mut dead, mut len) = (0u32, 0usize);
                    let mut chars = [0u16; 8];
                    let ok = UCKeyTranslate(layout.cast(), vk, DOWN, m, kind, NO_DEAD_KEYS, &mut dead, chars.len(), &mut len, chars.as_mut_ptr()) == 0;
                    all.push(if ok { String::from_utf16_lossy(&chars[..len.min(chars.len())]) } else { String::new() });
                }
                out.insert(place, all);
            }
            CFRelease(src);
            Some(out)
        }
    }

    fn text(s: CFStringRef) -> String {
        if s.is_null() {
            return String::new();
        }
        let mut buf = [0 as c_char; 256];
        // SAFETY: s is a CFString the input source owns; buf is ours and its size is given
        if unsafe { CFStringGetCString(s, buf.as_mut_ptr(), buf.len() as isize, UTF8) } == 0 {
            return String::new();
        }
        // SAFETY: CFStringGetCString wrote a NUL-ended string into buf
        unsafe { CStr::from_ptr(buf.as_ptr()) }.to_string_lossy().into_owned()
    }

    pub fn current() -> Option<super::Layout> {
        // SAFETY: Text Input Source Services on the main thread (the caller's
        // promise); the copy is released here, its properties aren't (Get rule)
        unsafe {
            let src = TISCopyCurrentKeyboardLayoutInputSource();
            if src.is_null() {
                return None;
            }
            let id = text(TISGetInputSourceProperty(src, kTISPropertyInputSourceID) as CFStringRef);
            let name = text(TISGetInputSourceProperty(src, kTISPropertyLocalizedName) as CFStringRef);
            CFRelease(src);
            super::from_mac(&id, &name)
        }
    }
}

#[cfg(windows)]
mod win {
    #[link(name = "user32")]
    extern "system" {
        fn GetKeyboardLayoutNameW(name: *mut u16) -> i32;
    }

    pub fn current() -> Option<super::Layout> {
        let mut buf = [0u16; 9];
        // SAFETY: KL_NAMELENGTH (9) wide characters, ours
        if unsafe { GetKeyboardLayoutNameW(buf.as_mut_ptr()) } == 0 {
            return None;
        }
        let klid = String::from_utf16_lossy(&buf[..8]);
        super::from_windows(&klid)
    }
}

#[cfg(all(unix, not(target_os = "macos")))]
mod linux {
    use std::process::{Command, Stdio};

    fn run(cmd: &str, args: &[&str]) -> Option<String> {
        let o = Command::new(cmd).args(args).stdin(Stdio::null()).stderr(Stdio::null()).output().ok()?;
        o.status.success().then(|| String::from_utf8_lossy(&o.stdout).into_owned())
    }

    pub fn current() -> Option<super::Layout> {
        // On a Zirah: what Control Panel › Keyboard set (the shell's session.json)
        let config = std::env::var_os("XDG_CONFIG_HOME")
            .map(std::path::PathBuf::from)
            .or_else(|| std::env::var_os("HOME").map(|h| std::path::PathBuf::from(h).join(".config")));
        if let Some(dir) = config {
            if let Ok(t) = std::fs::read_to_string(dir.join("zirah/session.json")) {
                if let Ok(v) = serde_json::from_str::<serde_json::Value>(&t) {
                    let l = v["input/xkb_layout"].as_str().unwrap_or("");
                    let var = v["input/xkb_variant"].as_str().unwrap_or("");
                    if !l.is_empty() {
                        let first_v = var.split(',').next().unwrap_or("");
                        let x = l.split(',').next().unwrap_or("").to_string();
                        if let Some(found) = super::from_xkb(&if first_v.is_empty() { x } else { format!("{x}+{first_v}") }) {
                            return Some(found);
                        }
                    }
                }
            }
        }
        for key in ["mru-sources", "sources"] {
            if let Some(found) = run("gsettings", &["get", "org.gnome.desktop.input-sources", key]).and_then(|t| super::from_gnome(&t)) {
                return Some(found);
            }
        }
        if let Some(found) = run("setxkbmap", &["-query"]).and_then(|t| super::from_setxkbmap(&t)) {
            return Some(found);
        }
        std::fs::read_to_string("/etc/default/keyboard").ok().and_then(|t| super::from_debian(&t))
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn macs() {
        let fr = from_mac("com.apple.keylayout.French", "French").unwrap();
        assert_eq!((fr.layout.as_str(), fr.variant.as_str(), fr.name.as_str()), ("fr", "mac", "French"));
        assert_eq!(from_mac("com.apple.keylayout.ABC", "").unwrap().layout, "us");
        assert_eq!(from_mac("com.apple.keylayout.Ukrainian", "").unwrap().variant, "macOS");
        assert_eq!(from_mac("com.apple.keylayout.SwissGerman", "").unwrap().name, "SwissGerman");
        assert!(from_mac("com.apple.keylayout.Klingon", "").is_none());
        assert!(from_mac("com.apple.inputmethod.Kotoeri.RomajiTyping.Japanese", "").is_none());
    }

    #[test]
    fn a_macs_places() {
        // each key once, each place once, as WebKit names them
        let mut vks: Vec<u16> = MAC_PLACES.iter().map(|p| p.0).collect();
        let mut places: Vec<&str> = MAC_PLACES.iter().map(|p| p.1).collect();
        vks.sort_unstable();
        vks.dedup();
        places.sort_unstable();
        places.dedup();
        assert_eq!((vks.len(), places.len()), (MAC_PLACES.len(), MAC_PLACES.len()));
        assert!(MAC_PLACES.contains(&(0x00, "KeyA")) && MAC_PLACES.contains(&(0x2F, "Period")) && MAC_PLACES.contains(&(0x41, "NumpadDecimal")));
    }

    /// On a Mac: this Mac's own layout (a Latin one, as the test Macs have)
    #[cfg(target_os = "macos")]
    #[test]
    fn what_a_macs_keys_type() {
        let t = typed().expect("a layout");
        assert_eq!(t.len(), MAC_PLACES.len());
        assert_eq!(t["Space"][0], " ");
        assert_eq!(t["Digit1"].len(), 4, "{:?}", t["Digit1"]);
        assert_eq!(t["Numpad5"][0], "5");
        // (the A key types no "j" on any layout this test runs on, and Shift changes it)
        assert!(!t["KeyA"].contains(&"j".to_string()), "{:?}", t["KeyA"]);
        assert_ne!(t["KeyA"][0], t["KeyA"][1]);
        assert_eq!(t["Backquote"].len(), 8);
        assert_eq!(t["Backquote"], t["IntlBackslash"]);
    }

    #[test]
    fn windows() {
        assert_eq!(from_windows("0000040C").unwrap(), of("fr", "", "French"));
        assert_eq!(from_windows("0000040c").unwrap().layout, "fr");
        assert_eq!(from_windows("00010409").unwrap().variant, "dvorak");
        assert!(from_windows("DEADBEEF").is_none());
    }

    #[test]
    fn xkb_ways() {
        assert_eq!(from_xkb("fr+oss").unwrap().variant, "oss");
        assert_eq!(from_xkb("us(dvorak),ru").unwrap().variant, "dvorak");
        assert_eq!(from_xkb("de").unwrap(), of("de", "", "de"));
        assert!(from_xkb("../x").is_none());
        assert_eq!(from_gnome("[('ibus', 'mozc-jp'), ('xkb', 'ch+fr')]").unwrap(), of("ch", "fr", "ch (fr)"));
        assert!(from_gnome("@a(ss) []").is_none());
        assert_eq!(from_debian("XKBMODEL=\"pc105\"\nXKBLAYOUT=\"gb,us\"\nXKBVARIANT=\"\"\n").unwrap().layout, "gb");
        assert_eq!(from_setxkbmap("rules:      evdev\nlayout:     es\nvariant:    winkeys\n").unwrap().variant, "winkeys");
    }
}
