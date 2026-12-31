//! This computer's clipboard, text and pictures, through each system's own
//! tools: no extra crate, nothing kept. Text: macOS pbcopy and pbpaste;
//! Windows PowerShell's Set-Clipboard and Get-Clipboard; Linux wl-copy/wl-paste
//! on Wayland, else xclip or xsel (whichever is there; without them the
//! clipboard stays local). Pictures, as PNG: macOS the pasteboard itself
//! (AppKit, through the Objective-C runtime every Mac has; TIFF, which most
//! Mac apps copy, made PNG); Windows PowerShell with .NET's clipboard; Linux
//! wl-paste/wl-copy or xclip with image/png.
use std::io::Write;
use std::process::{Command, Stdio};

fn quiet(cmd: &mut Command) -> &mut Command {
    #[cfg(windows)]
    {
        use std::os::windows::process::CommandExt;
        // no console window flashing up
        cmd.creation_flags(0x0800_0000);
    }
    cmd.stderr(Stdio::null())
}

fn feed(mut cmd: Command, text: &str) -> bool {
    let Ok(mut child) = quiet(&mut cmd).stdin(Stdio::piped()).stdout(Stdio::null()).spawn() else { return false };
    if let Some(mut stdin) = child.stdin.take() {
        let _ = stdin.write_all(text.as_bytes());
    }
    child.wait().map(|s| s.success()).unwrap_or(false)
}

fn take(mut cmd: Command) -> Option<String> {
    let out = quiet(&mut cmd).stdin(Stdio::null()).output().ok()?;
    if !out.status.success() {
        return None;
    }
    String::from_utf8(out.stdout).ok()
}

#[cfg(target_os = "macos")]
fn utf8(mut c: Command) -> Command {
    c.env("LANG", "en_US.UTF-8").env("LC_CTYPE", "UTF-8");
    c
}

pub fn write(text: &str) -> bool {
    #[cfg(target_os = "macos")]
    {
        feed(utf8(Command::new("/usr/bin/pbcopy")), text)
    }
    #[cfg(windows)]
    {
        let mut c = Command::new("powershell");
        c.args(["-NoProfile", "-NonInteractive", "-Command", "[Console]::InputEncoding=[Text.Encoding]::UTF8; Set-Clipboard -Value ([Console]::In.ReadToEnd())"]);
        feed(c, text)
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        if std::env::var_os("WAYLAND_DISPLAY").is_some() && feed(Command::new("wl-copy"), text) {
            return true;
        }
        let mut x = Command::new("xclip");
        x.args(["-selection", "clipboard"]);
        if feed(x, text) {
            return true;
        }
        let mut s = Command::new("xsel");
        s.args(["--clipboard", "--input"]);
        feed(s, text)
    }
}

/// What a password manager copied: marked so that clipboard tools pass it over
/// (macOS org.nspasteboard's concealed and transient types; KeePassXC and
/// others' x-kde-passwordManagerHint on Linux; on Windows read() and
/// read_picture() look themselves). It never goes to the Zirah
pub fn secret() -> bool {
    #[cfg(target_os = "macos")]
    {
        mac::Board::general().is_some_and(|b| b.has_any(&[c"org.nspasteboard.ConcealedType", c"org.nspasteboard.TransientType"]))
    }
    #[cfg(windows)]
    {
        false
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        let hint = |types: String| types.lines().any(|t| t.trim() == "x-kde-passwordManagerHint");
        if std::env::var_os("WAYLAND_DISPLAY").is_some() {
            let mut l = Command::new("wl-paste");
            l.arg("--list-types");
            if let Some(types) = take(l) {
                return hint(types);
            }
        }
        let mut t = Command::new("xclip");
        t.args(["-selection", "clipboard", "-t", "TARGETS", "-o"]);
        take(t).is_some_and(hint)
    }
}

/// Windows: a password manager's copy is marked so clipboard tools pass it over
#[cfg(windows)]
const NOT_SECRET: &str = "Add-Type -AssemblyName System.Windows.Forms; \
     if ([Windows.Forms.Clipboard]::ContainsData('ExcludeClipboardContentFromMonitorProcessing') -or \
         [Windows.Forms.Clipboard]::ContainsData('Clipboard Viewer Ignore')) { exit 3 }; ";

pub fn read() -> Option<String> {
    #[cfg(target_os = "macos")]
    {
        take(utf8(Command::new("/usr/bin/pbpaste")))
    }
    #[cfg(windows)]
    {
        let mut c = Command::new("powershell");
        c.args(["-NoProfile", "-NonInteractive", "-STA", "-Command",
                &format!("{NOT_SECRET}[Console]::OutputEncoding=[Text.Encoding]::UTF8; Get-Clipboard -Raw")]);
        take(c).map(|t| t.strip_suffix("\r\n").map(str::to_string).unwrap_or(t))
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        if std::env::var_os("WAYLAND_DISPLAY").is_some() {
            let mut w = Command::new("wl-paste");
            w.arg("--no-newline");
            if let Some(t) = take(w) {
                return Some(t);
            }
        }
        let mut x = Command::new("xclip");
        x.args(["-selection", "clipboard", "-o"]);
        if let Some(t) = take(x) {
            return Some(t);
        }
        let mut s = Command::new("xsel");
        s.args(["--clipboard", "--output"]);
        take(s)
    }
}

/// The most a picture may be, either way (src/remote/line/src/carry.rs MOST_PICTURE)
pub const MOST_PICTURE: usize = 16 << 20;

fn is_png(b: &[u8]) -> bool {
    b.len() > 8 && b.len() <= MOST_PICTURE && b.starts_with(b"\x89PNG\r\n\x1a\n")
}

/// A picture on this computer's clipboard, as PNG (when there's no text: the
/// caller asks for text first)
pub fn read_picture() -> Option<Vec<u8>> {
    #[cfg(target_os = "macos")]
    {
        mac::Board::general().and_then(|b| b.read_png())
    }
    #[cfg(windows)]
    {
        // (.NET's clipboard wants a single-threaded apartment: -STA)
        let mut c = Command::new("powershell");
        c.args(["-NoProfile", "-NonInteractive", "-STA", "-Command",
                &format!("{NOT_SECRET}Add-Type -AssemblyName System.Drawing; $i = [Windows.Forms.Clipboard]::GetImage(); \
                 if ($i) {{ $m = New-Object IO.MemoryStream; $i.Save($m, [Drawing.Imaging.ImageFormat]::Png); [Convert]::ToBase64String($m.ToArray()) }}")]);
        let b64 = take(c)?;
        base64(b64.trim()).filter(|b| is_png(b))
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        let read = |mut c: Command| -> Option<Vec<u8>> {
            let out = quiet(&mut c).stdin(Stdio::null()).output().ok()?;
            (out.status.success() && is_png(&out.stdout)).then_some(out.stdout)
        };
        if std::env::var_os("WAYLAND_DISPLAY").is_some() {
            let mut l = Command::new("wl-paste");
            l.arg("--list-types");
            if let Some(types) = take(l) {
                if types.lines().any(|t| t.trim() == "image/png") {
                    let mut w = Command::new("wl-paste");
                    w.args(["--no-newline", "--type", "image/png"]);
                    return read(w);
                }
                return None;
            }
        }
        let mut t = Command::new("xclip");
        t.args(["-selection", "clipboard", "-t", "TARGETS", "-o"]);
        if take(t)?.lines().any(|t| t.trim() == "image/png") {
            let mut x = Command::new("xclip");
            x.args(["-selection", "clipboard", "-t", "image/png", "-o"]);
            return read(x);
        }
        None
    }
}

/// A PNG picture onto this computer's clipboard (copied on the Zirah)
pub fn write_picture(png: &[u8]) -> bool {
    if !is_png(png) {
        return false;
    }
    #[cfg(target_os = "macos")]
    {
        mac::Board::general().is_some_and(|b| b.write_png(png))
    }
    #[cfg(windows)]
    {
        let mut c = Command::new("powershell");
        c.args(["-NoProfile", "-NonInteractive", "-STA", "-Command",
                "Add-Type -AssemblyName System.Windows.Forms,System.Drawing; \
                 $b = [Convert]::FromBase64String([Console]::In.ReadToEnd().Trim()); $m = New-Object IO.MemoryStream(,$b); \
                 [Windows.Forms.Clipboard]::SetImage([Drawing.Image]::FromStream($m))"]);
        feed(c, &to_base64(png))
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        let give = |mut c: Command| -> bool {
            let Ok(mut child) = quiet(&mut c).stdin(Stdio::piped()).stdout(Stdio::null()).spawn() else { return false };
            if let Some(mut stdin) = child.stdin.take() {
                let _ = stdin.write_all(png);
            }
            child.wait().map(|s| s.success()).unwrap_or(false)
        };
        if std::env::var_os("WAYLAND_DISPLAY").is_some() {
            let mut w = Command::new("wl-copy");
            w.args(["--type", "image/png"]);
            if give(w) {
                return true;
            }
        }
        let mut x = Command::new("xclip");
        x.args(["-selection", "clipboard", "-t", "image/png", "-i"]);
        give(x)
    }
}

#[cfg(any(windows, test))]
const B64: &[u8; 64] = b"ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

#[cfg(any(windows, test))]
fn to_base64(b: &[u8]) -> String {
    let mut out = String::with_capacity(b.len().div_ceil(3) * 4);
    for c in b.chunks(3) {
        let n = (c[0] as u32) << 16 | (*c.get(1).unwrap_or(&0) as u32) << 8 | *c.get(2).unwrap_or(&0) as u32;
        for i in 0..4 {
            out.push(if i <= c.len() { B64[(n >> (18 - 6 * i) & 63) as usize] as char } else { '=' });
        }
    }
    out
}

#[cfg(any(windows, test))]
fn base64(s: &str) -> Option<Vec<u8>> {
    let mut out = Vec::with_capacity(s.len() / 4 * 3);
    let (mut acc, mut bits) = (0u32, 0);
    for ch in s.bytes() {
        if ch == b'=' {
            break;
        }
        if ch.is_ascii_whitespace() {
            continue;
        }
        let v = B64.iter().position(|&x| x == ch)? as u32;
        acc = acc << 6 | v;
        bits += 6;
        if bits >= 8 {
            bits -= 8;
            out.push((acc >> bits) as u8);
        }
    }
    (out.len() <= MOST_PICTURE).then_some(out)
}

/// The pasteboard, through AppKit (NSPasteboard) by the Objective-C runtime
#[cfg(target_os = "macos")]
mod mac {
    use std::ffi::{c_void, CStr};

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
        static NSPasteboardTypePNG: Id;
        static NSPasteboardTypeTIFF: Id;
    }

    const PNG_FILE: usize = 4; // NSBitmapImageFileTypePNG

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
    unsafe fn usize0(o: Id, s: &CStr) -> usize {
        let f: extern "C" fn(Id, Id) -> usize = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s))
    }
    unsafe fn ptr0(o: Id, s: &CStr) -> *const u8 {
        let f: extern "C" fn(Id, Id) -> *const u8 = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s))
    }
    unsafe fn bool1(o: Id, s: &CStr, a: Id) -> bool {
        let f: extern "C" fn(Id, Id, Id) -> u8 = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s), a) != 0
    }
    unsafe fn string(s: &CStr) -> Id {
        let f: extern "C" fn(Id, Id, *const std::ffi::c_char) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(class(c"NSString"), sel(c"stringWithUTF8String:"), s.as_ptr())
    }
    unsafe fn bool2(o: Id, s: &CStr, a: Id, b: Id) -> bool {
        let f: extern "C" fn(Id, Id, Id, Id) -> u8 = std::mem::transmute(objc_msgSend as *const c_void);
        f(o, sel(s), a, b) != 0
    }
    unsafe fn data_with(bytes: &[u8]) -> Id {
        let f: extern "C" fn(Id, Id, *const u8, usize) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(class(c"NSData"), sel(c"dataWithBytes:length:"), bytes.as_ptr(), bytes.len())
    }
    unsafe fn png_of(rep: Id) -> Id {
        let f: extern "C" fn(Id, Id, usize, Id) -> Id = std::mem::transmute(objc_msgSend as *const c_void);
        f(rep, sel(c"representationUsingType:properties:"), PNG_FILE, id0(class(c"NSDictionary"), c"dictionary"))
    }
    unsafe fn bytes_of(data: Id) -> Option<Vec<u8>> {
        if data.is_null() {
            return None;
        }
        let n = usize0(data, c"length");
        let p = ptr0(data, c"bytes");
        if n == 0 || p.is_null() || n > super::MOST_PICTURE {
            return None;
        }
        Some(std::slice::from_raw_parts(p, n).to_vec())
    }

    /// Autoreleased objects made meanwhile go when it does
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

    pub struct Board {
        board: Id,
        own: bool,
    }

    impl Board {
        /// The clipboard (the general pasteboard)
        pub fn general() -> Option<Board> {
            let _pool = Pool::new();
            let b = unsafe { id0(class(c"NSPasteboard"), c"generalPasteboard") };
            (!b.is_null()).then_some(Board { board: b, own: false })
        }
        /// A pasteboard of its own, for the tests (never the person's clipboard)
        #[cfg(test)]
        pub fn private() -> Option<Board> {
            let _pool = Pool::new();
            let b = unsafe { id0(class(c"NSPasteboard"), c"pasteboardWithUniqueName") };
            (!b.is_null()).then(|| Board { board: unsafe { id0(b, c"retain") }, own: true })
        }

        /// One of these kinds is on it
        pub fn has_any(&self, kinds: &[&CStr]) -> bool {
            let _pool = Pool::new();
            unsafe {
                let types = id0(self.board, c"types");
                !types.is_null() && kinds.iter().any(|k| bool1(types, c"containsObject:", string(k)))
            }
        }

        pub fn read_png(&self) -> Option<Vec<u8>> {
            let _pool = Pool::new();
            unsafe {
                if let Some(png) = bytes_of(id1(self.board, c"dataForType:", NSPasteboardTypePNG)) {
                    return Some(png).filter(|b| super::is_png(b));
                }
                // What most Mac apps copy: TIFF, made PNG here
                let tiff = id1(self.board, c"dataForType:", NSPasteboardTypeTIFF);
                if tiff.is_null() || usize0(tiff, c"length") > 4 * super::MOST_PICTURE {
                    return None;
                }
                let rep = id1(class(c"NSBitmapImageRep"), c"imageRepWithData:", tiff);
                if rep.is_null() {
                    return None;
                }
                bytes_of(png_of(rep)).filter(|b| super::is_png(b))
            }
        }

        pub fn write_png(&self, png: &[u8]) -> bool {
            let _pool = Pool::new();
            unsafe {
                let data = data_with(png);
                if data.is_null() {
                    return false;
                }
                // TIFF too, for the apps that only read that
                let rep = id1(class(c"NSBitmapImageRep"), c"imageRepWithData:", data);
                if rep.is_null() {
                    return false;
                }
                let tiff = id0(rep, c"TIFFRepresentation");
                usize0(self.board, c"clearContents");
                let ok = bool2(self.board, c"setData:forType:", data, NSPasteboardTypePNG);
                if !tiff.is_null() {
                    bool2(self.board, c"setData:forType:", tiff, NSPasteboardTypeTIFF);
                }
                ok
            }
        }

        #[cfg(test)]
        pub fn put_marked(&self, kind: &CStr) -> bool {
            let _pool = Pool::new();
            unsafe {
                usize0(self.board, c"clearContents");
                bool2(self.board, c"setData:forType:", data_with(b"x"), string(kind))
            }
        }

        #[cfg(test)]
        pub fn put_tiff_of(&self, png: &[u8]) -> bool {
            let _pool = Pool::new();
            unsafe {
                let rep = id1(class(c"NSBitmapImageRep"), c"imageRepWithData:", data_with(png));
                let tiff = id0(rep, c"TIFFRepresentation");
                usize0(self.board, c"clearContents");
                !tiff.is_null() && bool2(self.board, c"setData:forType:", tiff, NSPasteboardTypeTIFF)
            }
        }
    }

    impl Drop for Board {
        fn drop(&mut self) {
            if self.own {
                unsafe {
                    id0(self.board, c"releaseGlobally");
                    id0(self.board, c"release");
                }
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    // A 2 × 2 PNG, red, green, blue and white
    fn png() -> Vec<u8> {
        fn crc(b: &[u8]) -> u32 {
            let mut c = 0xFFFF_FFFFu32;
            for &x in b {
                c ^= x as u32;
                for _ in 0..8 {
                    c = if c & 1 != 0 { 0xEDB8_8320 ^ (c >> 1) } else { c >> 1 };
                }
            }
            !c
        }
        fn adler(b: &[u8]) -> u32 {
            let (mut a, mut s) = (1u32, 0u32);
            for &x in b {
                a = (a + x as u32) % 65521;
                s = (s + a) % 65521;
            }
            s << 16 | a
        }
        fn chunk(out: &mut Vec<u8>, kind: &[u8], data: &[u8]) {
            out.extend_from_slice(&(data.len() as u32).to_be_bytes());
            let mut c = kind.to_vec();
            c.extend_from_slice(data);
            out.extend_from_slice(&c);
            out.extend_from_slice(&crc(&c).to_be_bytes());
        }
        let raw: Vec<u8> = [&[0u8, 255, 0, 0, 0, 255, 0][..], &[0, 0, 0, 255, 255, 255, 255]].concat();
        let mut z = vec![0x78, 0x01, 1, raw.len() as u8, 0, !(raw.len() as u8), 0xFF];
        z.extend_from_slice(&raw);
        z.extend_from_slice(&adler(&raw).to_be_bytes());
        let mut out = b"\x89PNG\r\n\x1a\n".to_vec();
        chunk(&mut out, b"IHDR", &[0, 0, 0, 2, 0, 0, 0, 2, 8, 2, 0, 0, 0]);
        chunk(&mut out, b"IDAT", &z);
        chunk(&mut out, b"IEND", &[]);
        out
    }

    #[test]
    fn base64_both_ways() {
        for n in 0..40usize {
            let b: Vec<u8> = (0..n as u8).map(|x| x.wrapping_mul(37)).collect();
            assert_eq!(base64(&to_base64(&b)).unwrap(), b);
        }
        assert_eq!(to_base64(b"Zirah"), "WmlyYWg=");
        assert!(base64("not*base64").is_none());
    }

    #[test]
    fn only_png_goes() {
        assert!(is_png(&png()));
        assert!(!is_png(b"GIF89a....."));
        assert!(!write_picture(b"\x89PNG"));
    }

    // A pasteboard of the test's own: a picture there and back, PNG as it
    // was, TIFF (as most Mac apps copy) made PNG
    #[cfg(target_os = "macos")]
    #[test]
    fn a_picture_through_a_pasteboard() {
        let b = mac::Board::private().expect("a pasteboard");
        assert!(b.read_png().is_none());
        let p = png();
        assert!(b.write_png(&p));
        assert_eq!(b.read_png().unwrap(), p);
        assert!(b.put_tiff_of(&p));
        let back = b.read_png().expect("TIFF made PNG");
        assert!(is_png(&back));
        // (the same 2 × 2 picture: its IHDR says so)
        assert_eq!(&back[16..24], &[0, 0, 0, 2, 0, 0, 0, 2]);
        // A password manager's copy is known as one
        let secret = [c"org.nspasteboard.ConcealedType", c"org.nspasteboard.TransientType"];
        assert!(!b.has_any(&secret));
        assert!(b.put_marked(c"org.nspasteboard.ConcealedType"));
        assert!(b.has_any(&secret));
    }
}
