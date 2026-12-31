// This computer's own shortcuts to the Zirah, while its picture fills the
// screen (CONTRACT.md "For work", W6): ⌘Tab and Alt+Tab, ⌘Space and the Win
// key go to the Zirah, all but one key: ⌃⌥⇧L (Ctrl+Alt+Shift+L) lets go,
// back to this computer's keys until the picture is clicked again.
//
// The page sends every key it sees (live.js); this takes only the keys the
// system would keep from it, and sends those itself, with the modifier keys
// (so ⌘ is down before Tab). Both ways go through one queue that sends each
// key down once and up once (the line's app.rs), so nothing is down twice.
// Only while this window has the keys (the window's own focus, kept here,
// not only the page's word): elsewhere this computer's shortcuts are its own.
// The tap and the hook see this computer's keys only then too: the Mac's tap
// is on only while the keys are the Zirah's, and Windows' hook is there only
// then (made when they go to the Zirah, taken away when they come back).
//
//   macOS    an event tap for the session (CoreGraphics). It needs
//            Accessibility (System Settings › Privacy & Security), asked for
//            once; without it the Mac keeps its shortcuts. Shortcuts macOS
//            handles before any tap (⌥⌘Esc, and maybe ⌘Space or ⌘Tab on some
//            versions) stay with the Mac, and so do ⌃⌘Q (it locks the Mac)
//            and ⌃⌘Space (the Mac's emoji, which go over as text).
//   Windows  a low-level keyboard hook (no permission needed). Ctrl+Alt+Del
//            belongs to Windows itself: the bar's button opens the Zirah's
//            lock and power menu instead. Win+L locks Windows, as ever (the
//            hook has the Win key, so it locks it itself).
//   Linux    the window takes the whole keyboard (GTK's seat grab: on X11 a
//            grab, on Wayland the shortcuts inhibitor, which GNOME asks the
//            person about once); the keys then come to the page as any other.
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Mutex;

/// Linux key codes (linux/input-event-codes.h)
pub mod ev {
    pub const ESC: u16 = 1;
    pub const TAB: u16 = 15;
    pub const LEFTCTRL: u16 = 29;
    pub const LEFTSHIFT: u16 = 42;
    pub const RIGHTSHIFT: u16 = 54;
    pub const LEFTALT: u16 = 56;
    pub const SPACE: u16 = 57;
    pub const F4: u16 = 62;
    pub const RIGHTCTRL: u16 = 97;
    pub const RIGHTALT: u16 = 100;
    pub const UP: u16 = 103;
    pub const LEFT: u16 = 105;
    pub const RIGHT: u16 = 106;
    pub const DOWN: u16 = 108;
    pub const LEFTMETA: u16 = 125;
    pub const RIGHTMETA: u16 = 126;
    pub const GRAVE: u16 = 41;
    pub const H: u16 = 35;
    pub const M: u16 = 50;
    pub const Q: u16 = 16;
    pub const L: u16 = 38;
    pub const K3: u16 = 4;
    pub const K4: u16 = 5;
    pub const K5: u16 = 6;
}

/// What a key event becomes while the Zirah has the keys
#[derive(Debug, PartialEq, Eq, Clone, Copy)]
pub enum Verdict {
    /// Not ours: this computer (and the page) have it
    Pass,
    /// A modifier: to the Zirah now, and this computer still sees it
    PassAndSend(u16, bool),
    /// A shortcut the system would take: to the Zirah only
    Take(u16, bool),
    /// ⌃⌥⇧L: let go
    LetGo,
    /// Windows' Win+L: this computer locks, as it would (the hook has the Win key)
    LockHere,
}

/// Modifiers down, as the hook or tap counts them
#[derive(Debug, Default, Clone, Copy)]
pub struct Mods {
    pub ctrl: bool,
    pub alt: bool,
    pub shift: bool,
    pub cmd: bool,
}

/// The decision, the same on each system: `code` is the Linux key code,
/// `modifier` that it is one (already counted in `m`)
pub fn verdict(code: u16, down: bool, modifier: bool, m: Mods, mac: bool) -> Verdict {
    if modifier {
        return Verdict::PassAndSend(code, down);
    }
    if code == ev::L && m.ctrl && m.alt && m.shift {
        return if down { Verdict::LetGo } else { Verdict::Take(code, down) };
    }
    let take = if mac {
        // ⌘Tab ⌘` ⌘Space ⌘H ⌘M, ⇧⌘3/4/5 (screenshots), ⌃ and the arrows (Spaces);
        // never ⌃⌘Q (the Mac locks) or ⌃⌘Space (its emoji and symbols)
        (m.cmd && !m.ctrl && matches!(code, ev::TAB | ev::GRAVE | ev::SPACE | ev::H | ev::M))
            || (m.cmd && m.shift && matches!(code, ev::K3 | ev::K4 | ev::K5))
            || (m.ctrl && !m.cmd && matches!(code, ev::UP | ev::DOWN | ev::LEFT | ev::RIGHT))
    } else {
        if m.cmd && code == ev::L && down {
            return Verdict::LockHere;
        }
        // anything with Win; Alt+Tab, Alt+Esc, Alt+Space, Alt+F4; Ctrl+Esc
        m.cmd || (m.alt && matches!(code, ev::TAB | ev::ESC | ev::SPACE | ev::F4)) || (m.ctrl && code == ev::ESC)
    };
    if take {
        Verdict::Take(code, down)
    } else {
        Verdict::Pass
    }
}

/// Where taken keys go: (Linux key code, down)
pub type Sink = Box<dyn Fn(u16, bool) + Send + Sync>;

struct Shared {
    sink: Option<Sink>,
    let_go: Option<Box<dyn Fn() + Send + Sync>>,
    mods: Mods,
    /// keys taken on their way down, so their way up is taken too
    taken: Vec<u16>,
    /// modifiers sent down from here (let go at the Zirah when this lets go)
    sent: Vec<u16>,
}

static ON: AtomicBool = AtomicBool::new(false);
/// This app's window has the keys (Tauri's window events, main.rs)
static FOCUSED: AtomicBool = AtomicBool::new(false);
static SHARED: Mutex<Shared> =
    Mutex::new(Shared { sink: None, let_go: None, mods: Mods { ctrl: false, alt: false, shift: false, cmd: false }, taken: Vec::new(), sent: Vec::new() });

/// A key event from the system's hook: what to do with it
fn decide(code: u16, down: bool, modifier: bool, mac: bool) -> Verdict {
    let mut s = SHARED.lock().unwrap_or_else(|e| e.into_inner());
    if modifier {
        match code {
            ev::LEFTCTRL | ev::RIGHTCTRL => s.mods.ctrl = down,
            ev::LEFTALT | ev::RIGHTALT => s.mods.alt = down,
            ev::LEFTSHIFT | ev::RIGHTSHIFT => s.mods.shift = down,
            ev::LEFTMETA | ev::RIGHTMETA => s.mods.cmd = down,
            _ => {}
        }
    }
    if !ON.load(Ordering::SeqCst) || !FOCUSED.load(Ordering::SeqCst) {
        // (a key taken on its way down goes up the same way, even after letting go)
        if !down && !modifier {
            if let Some(i) = s.taken.iter().position(|c| *c == code) {
                s.taken.remove(i);
                if let Some(sink) = &s.sink {
                    sink(code, false);
                }
                return Verdict::Take(code, false);
            }
        }
        return Verdict::Pass;
    }
    let mut v = verdict(code, down, modifier, s.mods, mac);
    // Windows: the Win key itself is taken too, or the Start menu opens when it's let go
    if !mac && modifier && matches!(code, ev::LEFTMETA | ev::RIGHTMETA) {
        v = Verdict::Take(code, down);
    }
    match v {
        Verdict::Take(c, d) => {
            if d {
                if !s.taken.contains(&c) {
                    s.taken.push(c);
                }
            } else {
                s.taken.retain(|x| *x != c);
            }
            if let Some(sink) = &s.sink {
                sink(c, d);
            }
        }
        Verdict::PassAndSend(c, d) => {
            if d {
                if !s.sent.contains(&c) {
                    s.sent.push(c);
                }
            } else {
                s.sent.retain(|x| *x != c);
            }
            if let Some(sink) = &s.sink {
                sink(c, d);
            }
        }
        Verdict::LetGo => {
            ON.store(false, Ordering::SeqCst);
            watch(false);
            if let Some(f) = &s.let_go {
                f();
            }
        }
        Verdict::LockHere | Verdict::Pass => {}
    }
    v
}

/// This app's window got the keys, or lost them (on the window's thread).
/// Losing them lets go at once, whatever the page says later.
pub fn focused(on: bool) {
    FOCUSED.store(on, Ordering::SeqCst);
    if !on && ON.load(Ordering::SeqCst) {
        set(false, false);
    } else if on && ON.load(Ordering::SeqCst) {
        // (taken while the window didn't have the keys: watched from now)
        SHARED.lock().unwrap_or_else(|e| e.into_inner()).mods = mods_now();
        watch(true);
    }
}

/// What this system can do now: "tap" (macOS, allowed), "permission" (macOS,
/// Accessibility not given yet), "hook" (Windows), "grab" (Linux), "none"
pub fn kind() -> &'static str {
    #[cfg(target_os = "macos")]
    {
        if mac::trusted(false) {
            "tap"
        } else {
            "permission"
        }
    }
    #[cfg(windows)]
    {
        "hook"
    }
    #[cfg(all(unix, not(target_os = "macos")))]
    {
        "grab"
    }
}

/// Ready for a connection: where taken keys go, and what letting go does.
/// The hook or tap sees nothing until `set(true)`.
pub fn prepare(sink: Sink, let_go: Box<dyn Fn() + Send + Sync>) {
    let mut s = SHARED.lock().unwrap_or_else(|e| e.into_inner());
    s.sink = Some(sink);
    s.let_go = Some(let_go);
    s.taken.clear();
    s.sent.clear();
}

/// The tap on (macOS) or the hook there (Windows) while the Zirah has the
/// keys; off and gone when it doesn't
fn watch(on: bool) {
    #[cfg(target_os = "macos")]
    {
        if on {
            mac::install();
        }
        mac::enable(on);
    }
    #[cfg(windows)]
    win::hook(on);
    let _ = on;
}

/// The modifiers down now, as the system has them (nothing counted them
/// while the tap or the hook was off)
fn mods_now() -> Mods {
    #[cfg(target_os = "macos")]
    {
        mac::mods_now()
    }
    #[cfg(windows)]
    {
        win::mods_now()
    }
    #[cfg(not(any(target_os = "macos", windows)))]
    {
        Mods::default()
    }
}

/// The Zirah has the keys (true) or this computer has them again. On macOS
/// with `ask`, Accessibility is asked for if it isn't given (System Settings
/// shows the switch). Linux: call on the window's thread.
pub fn set(on: bool, ask: bool) -> &'static str {
    let _ = ask;
    #[cfg(target_os = "macos")]
    if on && !mac::trusted(ask) {
        ON.store(false, Ordering::SeqCst);
        watch(false);
        return "permission";
    }
    if on {
        SHARED.lock().unwrap_or_else(|e| e.into_inner()).mods = mods_now();
    }
    let was = ON.swap(on, Ordering::SeqCst);
    if was && !on {
        release();
    }
    // (only while the window has the keys too: focused() starts it later)
    watch(on && FOCUSED.load(Ordering::SeqCst));
    #[cfg(all(unix, not(target_os = "macos")))]
    return if linux::grab(on) || !on { kind() } else { "none" };
    #[allow(unreachable_code)]
    kind()
}

/// Keys taken and modifiers sent, still down, go up at the Zirah (one that
/// the page let go of already isn't sent twice: app.rs)
fn release() {
    let mut s = SHARED.lock().unwrap_or_else(|e| e.into_inner());
    let mut up = std::mem::take(&mut s.taken);
    up.append(&mut s.sent);
    if let Some(sink) = &s.sink {
        for c in up {
            sink(c, false);
        }
    }
}

/// The connection ended. From any thread (Linux: the grab ends on GTK's own)
pub fn done() {
    if ON.swap(false, Ordering::SeqCst) {
        release();
    }
    watch(false);
    #[cfg(all(unix, not(target_os = "macos")))]
    linux::ungrab_soon();
    let mut s = SHARED.lock().unwrap_or_else(|e| e.into_inner());
    s.sink = None;
    s.let_go = None;
    s.sent.clear();
}

// ---------------------------------------------------------------- macOS

/// A Mac's virtual key code (Carbon's kVK_…) as a Linux key code, and whether it's a modifier
#[allow(dead_code)] // (each system has its own; the tests try them all)
pub fn mac_key(vk: u16) -> Option<(u16, bool)> {
    Some(match vk {
        0x37 => (ev::LEFTMETA, true),
        0x36 => (ev::RIGHTMETA, true),
        0x38 => (ev::LEFTSHIFT, true),
        0x3C => (ev::RIGHTSHIFT, true),
        0x3A => (ev::LEFTALT, true),
        0x3D => (ev::RIGHTALT, true),
        0x3B => (ev::LEFTCTRL, true),
        0x3E => (ev::RIGHTCTRL, true),
        0x30 => (ev::TAB, false),
        0x31 => (ev::SPACE, false),
        0x32 => (ev::GRAVE, false),
        0x35 => (ev::ESC, false),
        0x04 => (ev::H, false),
        0x2E => (ev::M, false),
        0x0C => (ev::Q, false),
        0x25 => (ev::L, false),
        0x14 => (ev::K3, false),
        0x15 => (ev::K4, false),
        0x17 => (ev::K5, false),
        0x7B => (ev::LEFT, false),
        0x7C => (ev::RIGHT, false),
        0x7D => (ev::DOWN, false),
        0x7E => (ev::UP, false),
        _ => return None,
    })
}

/// Which side's modifier is down, from a flags-changed event's device bits
#[allow(dead_code)] // (each system has its own; the tests try them all)
pub fn mac_modifier_down(vk: u16, flags: u64) -> bool {
    let bit = match vk {
        0x3B => 0x0000_0001, // NX_DEVICELCTLKEYMASK
        0x38 => 0x0000_0002, // NX_DEVICELSHIFTKEYMASK
        0x3C => 0x0000_0004, // NX_DEVICERSHIFTKEYMASK
        0x37 => 0x0000_0008, // NX_DEVICELCMDKEYMASK
        0x36 => 0x0000_0010, // NX_DEVICERCMDKEYMASK
        0x3A => 0x0000_0020, // NX_DEVICELALTKEYMASK
        0x3D => 0x0000_0040, // NX_DEVICERALTKEYMASK
        0x3E => 0x0000_2000, // NX_DEVICERCTLKEYMASK
        _ => return false,
    };
    flags & bit != 0
}

#[cfg(target_os = "macos")]
mod mac {
    use std::ffi::c_void;
    use std::sync::atomic::{AtomicBool, AtomicPtr, Ordering};

    type CFTypeRef = *const c_void;
    type CGEventRef = *mut c_void;
    type CFMachPortRef = *mut c_void;
    type TapCallback = extern "C" fn(*mut c_void, u32, CGEventRef, *mut c_void) -> CGEventRef;

    #[repr(C)]
    struct CFDictionaryKeyCallBacks([usize; 6]);
    #[repr(C)]
    struct CFDictionaryValueCallBacks([usize; 5]);

    #[link(name = "CoreGraphics", kind = "framework")]
    extern "C" {
        fn CGEventTapCreate(tap: u32, place: u32, options: u32, events: u64, callback: TapCallback, info: *mut c_void) -> CFMachPortRef;
        fn CGEventTapEnable(tap: CFMachPortRef, enable: bool);
        fn CGEventGetIntegerValueField(event: CGEventRef, field: u32) -> i64;
        fn CGEventGetFlags(event: CGEventRef) -> u64;
        fn CGEventSourceFlagsState(state: i32) -> u64;
    }
    #[link(name = "CoreFoundation", kind = "framework")]
    extern "C" {
        fn CFMachPortCreateRunLoopSource(alloc: CFTypeRef, port: CFMachPortRef, order: isize) -> *mut c_void;
        fn CFRunLoopGetCurrent() -> *mut c_void;
        fn CFRunLoopAddSource(rl: *mut c_void, source: *mut c_void, mode: CFTypeRef);
        fn CFRunLoopRun();
        fn CFDictionaryCreate(
            alloc: CFTypeRef,
            keys: *const CFTypeRef,
            values: *const CFTypeRef,
            n: isize,
            kcb: *const CFDictionaryKeyCallBacks,
            vcb: *const CFDictionaryValueCallBacks,
        ) -> CFTypeRef;
        fn CFRelease(cf: CFTypeRef);
        static kCFRunLoopCommonModes: CFTypeRef;
        static kCFBooleanTrue: CFTypeRef;
        static kCFTypeDictionaryKeyCallBacks: CFDictionaryKeyCallBacks;
        static kCFTypeDictionaryValueCallBacks: CFDictionaryValueCallBacks;
    }
    #[link(name = "ApplicationServices", kind = "framework")]
    extern "C" {
        fn AXIsProcessTrustedWithOptions(options: CFTypeRef) -> bool;
        static kAXTrustedCheckOptionPrompt: CFTypeRef;
    }

    const SESSION_TAP: u32 = 1;
    const HEAD_INSERT: u32 = 0;
    const ACTIVE_FILTER: u32 = 0;
    const KEY_DOWN: u32 = 10;
    const KEY_UP: u32 = 11;
    const FLAGS_CHANGED: u32 = 12;
    const DISABLED_BY_TIMEOUT: u32 = 0xFFFF_FFFE;
    const DISABLED_BY_INPUT: u32 = 0xFFFF_FFFF;
    const KEYCODE_FIELD: u32 = 9;

    static TAP: AtomicPtr<c_void> = AtomicPtr::new(std::ptr::null_mut());
    static ASKED: AtomicBool = AtomicBool::new(false);

    pub fn trusted(ask: bool) -> bool {
        // (the system's question comes at most once a run)
        let prompt = ask && !ASKED.swap(true, Ordering::SeqCst);
        // SAFETY: a one-entry CFDictionary of CF constants, released after the call
        unsafe {
            if !prompt {
                return AXIsProcessTrustedWithOptions(std::ptr::null());
            }
            let keys = [kAXTrustedCheckOptionPrompt];
            let values = [kCFBooleanTrue];
            let opts = CFDictionaryCreate(std::ptr::null(), keys.as_ptr(), values.as_ptr(), 1, &kCFTypeDictionaryKeyCallBacks, &kCFTypeDictionaryValueCallBacks);
            let ok = AXIsProcessTrustedWithOptions(opts);
            if !opts.is_null() {
                CFRelease(opts);
            }
            ok
        }
    }

    extern "C" fn tapped(_proxy: *mut c_void, kind: u32, event: CGEventRef, _info: *mut c_void) -> CGEventRef {
        if kind == DISABLED_BY_TIMEOUT || kind == DISABLED_BY_INPUT {
            // the system turns a slow tap off: on again, while the Zirah has the keys
            let tap = TAP.load(Ordering::SeqCst);
            if !tap.is_null() && super::ON.load(Ordering::SeqCst) && super::FOCUSED.load(Ordering::SeqCst) {
                // SAFETY: our tap, made in install()
                unsafe { CGEventTapEnable(tap, true) };
            }
            return event;
        }
        if kind != KEY_DOWN && kind != KEY_UP && kind != FLAGS_CHANGED {
            return event;
        }
        // SAFETY: a key event the system gave this tap
        let (vk, flags) = unsafe { (CGEventGetIntegerValueField(event, KEYCODE_FIELD) as u16, CGEventGetFlags(event)) };
        let Some((code, modifier)) = super::mac_key(vk) else { return event };
        let down = if kind == FLAGS_CHANGED { super::mac_modifier_down(vk, flags) } else { kind == KEY_DOWN };
        if kind == FLAGS_CHANGED && !modifier {
            return event;
        }
        match super::decide(code, down, modifier, true) {
            super::Verdict::Take(..) | super::Verdict::LetGo => std::ptr::null_mut(),
            _ => event,
        }
    }

    /// The tap on or off (it sees no key while off)
    pub fn enable(on: bool) {
        let tap = TAP.load(Ordering::SeqCst);
        if !tap.is_null() {
            // SAFETY: our tap, made in install()
            unsafe { CGEventTapEnable(tap, on) };
        }
    }

    /// The modifiers down now (the session's own state)
    pub fn mods_now() -> super::Mods {
        // SAFETY: a plain query (kCGEventSourceStateCombinedSessionState)
        let f = unsafe { CGEventSourceFlagsState(0) };
        super::Mods { shift: f & 0x2_0000 != 0, ctrl: f & 0x4_0000 != 0, alt: f & 0x8_0000 != 0, cmd: f & 0x10_0000 != 0 }
    }

    /// The tap, once, made off (enable() turns it on)
    pub fn install() {
        if !TAP.load(Ordering::SeqCst).is_null() || !trusted(false) {
            return;
        }
        let (tx, rx) = std::sync::mpsc::channel::<bool>();
        let _ = std::thread::Builder::new().name("zirah-keys".into()).spawn(move || {
            let mask = (1u64 << KEY_DOWN) | (1u64 << KEY_UP) | (1u64 << FLAGS_CHANGED);
            // SAFETY: CoreGraphics' event tap on this thread's own run loop, kept for the app's life
            unsafe {
                let tap = CGEventTapCreate(SESSION_TAP, HEAD_INSERT, ACTIVE_FILTER, mask, tapped, std::ptr::null_mut());
                if tap.is_null() {
                    let _ = tx.send(false);
                    return;
                }
                CGEventTapEnable(tap, false);
                TAP.store(tap, Ordering::SeqCst);
                let source = CFMachPortCreateRunLoopSource(std::ptr::null(), tap, 0);
                CFRunLoopAddSource(CFRunLoopGetCurrent(), source, kCFRunLoopCommonModes);
                let _ = tx.send(true);
                CFRunLoopRun();
            }
        });
        let _ = rx.recv_timeout(std::time::Duration::from_secs(2));
    }
}

// ---------------------------------------------------------------- Windows

/// A Windows scan code (set 1) and its extended bit as a Linux key code, and
/// whether it's a modifier. Set 1's codes are Linux's own below 0x59.
#[allow(dead_code)] // (each system has its own; the tests try them all)
pub fn windows_key(scan: u32, extended: bool) -> Option<(u16, bool)> {
    let scan = scan & 0xff;
    let code: u16 = if extended {
        match scan {
            0x1C => 96,
            0x1D => ev::RIGHTCTRL,
            0x35 => 98,
            0x38 => ev::RIGHTALT,
            0x47 => 102,
            0x48 => ev::UP,
            0x49 => 104,
            0x4B => ev::LEFT,
            0x4D => ev::RIGHT,
            0x4F => 107,
            0x50 => ev::DOWN,
            0x51 => 109,
            0x52 => 110,
            0x53 => 111,
            0x5B => ev::LEFTMETA,
            0x5C => ev::RIGHTMETA,
            0x5D => 127,
            _ => return None,
        }
    } else if (1..0x59).contains(&scan) {
        scan as u16
    } else {
        return None;
    };
    let modifier = matches!(code, ev::LEFTCTRL | ev::RIGHTCTRL | ev::LEFTALT | ev::RIGHTALT | ev::LEFTSHIFT | ev::RIGHTSHIFT | ev::LEFTMETA | ev::RIGHTMETA);
    Some((code, modifier))
}

#[cfg(windows)]
mod win {
    use std::ffi::c_void;
    use std::sync::OnceLock;

    #[repr(C)]
    struct KbdLlHookStruct {
        vk_code: u32,
        scan_code: u32,
        flags: u32,
        time: u32,
        extra: usize,
    }
    #[repr(C)]
    struct Msg {
        hwnd: *mut c_void,
        message: u32,
        wparam: usize,
        lparam: isize,
        time: u32,
        pt: [i32; 2],
        private: u32,
    }
    type HookProc = unsafe extern "system" fn(i32, usize, isize) -> isize;

    #[link(name = "user32")]
    extern "system" {
        fn SetWindowsHookExW(id: i32, proc_: HookProc, module: *mut c_void, thread: u32) -> *mut c_void;
        fn UnhookWindowsHookEx(hook: *mut c_void) -> i32;
        fn CallNextHookEx(hook: *mut c_void, code: i32, wparam: usize, lparam: isize) -> isize;
        fn GetMessageW(msg: *mut Msg, hwnd: *mut c_void, min: u32, max: u32) -> i32;
        fn PeekMessageW(msg: *mut Msg, hwnd: *mut c_void, min: u32, max: u32, remove: u32) -> i32;
        fn PostThreadMessageW(thread: u32, msg: u32, wparam: usize, lparam: isize) -> i32;
        fn GetAsyncKeyState(vk: i32) -> i16;
        fn LockWorkStation() -> i32;
        fn GetForegroundWindow() -> *mut c_void;
        fn GetWindowThreadProcessId(hwnd: *mut c_void, pid: *mut u32) -> u32;
    }
    #[link(name = "kernel32")]
    extern "system" {
        fn GetModuleHandleW(name: *const u16) -> *mut c_void;
        fn GetCurrentProcessId() -> u32;
        fn GetCurrentThreadId() -> u32;
    }

    /// The window in front is this app's
    unsafe fn ours_in_front() -> bool {
        let w = GetForegroundWindow();
        if w.is_null() {
            return false;
        }
        let mut pid = 0u32;
        GetWindowThreadProcessId(w, &mut pid);
        pid == GetCurrentProcessId()
    }

    const WH_KEYBOARD_LL: i32 = 13;
    const WM_KEYDOWN: usize = 0x100;
    const WM_SYSKEYDOWN: usize = 0x104;
    const LLKHF_EXTENDED: u32 = 0x01;
    const LLKHF_INJECTED: u32 = 0x10;
    const LLKHF_UP: u32 = 0x80;
    /// To the hook's thread (WM_APP + 1, + 2): make the hook, take it away
    const HOOK: u32 = 0x8001;
    const UNHOOK: u32 = 0x8002;

    /// The hook's thread, with its message loop (made once; it holds no hook until told)
    static THREAD: OnceLock<u32> = OnceLock::new();

    unsafe extern "system" fn hooked(code: i32, wparam: usize, lparam: isize) -> isize {
        if code >= 0 && lparam != 0 {
            // SAFETY: for WH_KEYBOARD_LL, lparam points at a KBDLLHOOKSTRUCT
            let k = &*(lparam as *const KbdLlHookStruct);
            // (keys other programs make up are theirs; and only while this app is in front)
            if k.flags & LLKHF_INJECTED == 0 {
                if let Some((ev, modifier)) = super::windows_key(k.scan_code, k.flags & LLKHF_EXTENDED != 0) {
                    let down = (wparam == WM_KEYDOWN || wparam == WM_SYSKEYDOWN) && k.flags & LLKHF_UP == 0;
                    let front = ours_in_front();
                    if !front {
                        super::focused(false);
                    }
                    match super::decide(ev, down, modifier, false) {
                        super::Verdict::Take(..) | super::Verdict::LetGo => return 1,
                        super::Verdict::LockHere => {
                            LockWorkStation();
                            return 1;
                        }
                        _ => {}
                    }
                }
            }
        }
        CallNextHookEx(std::ptr::null_mut(), code, wparam, lparam)
    }

    fn thread() -> u32 {
        *THREAD.get_or_init(|| {
            let (tx, rx) = std::sync::mpsc::channel::<u32>();
            let _ = std::thread::Builder::new().name("zirah-keys".into()).spawn(move || {
                // SAFETY: this thread's own message queue (made by the first peek, before
                // anyone posts to it), and a low-level keyboard hook only while told to
                unsafe {
                    let mut msg: Msg = std::mem::zeroed();
                    PeekMessageW(&mut msg, std::ptr::null_mut(), 0, 0, 0);
                    let _ = tx.send(GetCurrentThreadId());
                    let mut hook: *mut c_void = std::ptr::null_mut();
                    while GetMessageW(&mut msg, std::ptr::null_mut(), 0, 0) > 0 {
                        if msg.hwnd.is_null() && msg.message == HOOK && hook.is_null() {
                            hook = SetWindowsHookExW(WH_KEYBOARD_LL, hooked, GetModuleHandleW(std::ptr::null()), 0);
                        } else if msg.hwnd.is_null() && msg.message == UNHOOK && !hook.is_null() {
                            UnhookWindowsHookEx(hook);
                            hook = std::ptr::null_mut();
                        }
                    }
                }
            });
            rx.recv_timeout(std::time::Duration::from_secs(2)).unwrap_or(0)
        })
    }

    /// The hook while the Zirah has the keys (on); taken away when it doesn't
    pub fn hook(on: bool) {
        let t = if on { thread() } else { THREAD.get().copied().unwrap_or(0) };
        if t != 0 {
            // SAFETY: a message to the hook's own thread
            unsafe { PostThreadMessageW(t, if on { HOOK } else { UNHOOK }, 0, 0) };
        }
    }

    /// The modifiers down now
    pub fn mods_now() -> super::Mods {
        // SAFETY: plain queries (VK_CONTROL, VK_MENU, VK_SHIFT, VK_LWIN, VK_RWIN)
        let down = |vk: i32| unsafe { GetAsyncKeyState(vk) } < 0;
        super::Mods { ctrl: down(0x11), alt: down(0x12), shift: down(0x10), cmd: down(0x5B) || down(0x5C) }
    }
}

// ---------------------------------------------------------------- Linux

#[cfg(all(unix, not(target_os = "macos")))]
mod linux {
    use std::ffi::c_void;

    #[repr(C)]
    struct GList {
        data: *mut c_void,
        next: *mut GList,
        prev: *mut GList,
    }
    #[link(name = "gtk-3")]
    extern "C" {
        fn gtk_window_list_toplevels() -> *mut GList;
        fn gtk_window_is_active(window: *mut c_void) -> i32;
        fn gtk_widget_get_window(widget: *mut c_void) -> *mut c_void;
    }
    #[link(name = "gdk-3")]
    extern "C" {
        fn gdk_display_get_default() -> *mut c_void;
        fn gdk_display_get_default_seat(display: *mut c_void) -> *mut c_void;
        fn gdk_seat_grab(
            seat: *mut c_void,
            window: *mut c_void,
            caps: u32,
            owner_events: i32,
            cursor: *mut c_void,
            event: *const c_void,
            prepare: *const c_void,
            data: *mut c_void,
        ) -> u32;
        fn gdk_seat_ungrab(seat: *mut c_void);
    }
    #[link(name = "glib-2.0")]
    extern "C" {
        fn g_list_free(list: *mut GList);
        fn g_idle_add(function: extern "C" fn(*mut c_void) -> i32, data: *mut c_void) -> u32;
    }

    extern "C" fn ungrab_now(_: *mut c_void) -> i32 {
        grab(false);
        0 // (G_SOURCE_REMOVE: once)
    }

    /// The grab ends on GTK's thread, from any thread (g_idle_add is safe from any)
    pub fn ungrab_soon() {
        // SAFETY: a plain function and no data
        unsafe {
            g_idle_add(ungrab_now, std::ptr::null_mut());
        }
    }
    const KEYBOARD: u32 = 1 << 3;

    /// The whole keyboard to this window (on), or back. On GTK's thread.
    pub fn grab(on: bool) -> bool {
        // SAFETY: GTK 3 on its own thread (the caller's promise); the list is freed, its windows aren't ours
        unsafe {
            let display = gdk_display_get_default();
            if display.is_null() {
                return false;
            }
            let seat = gdk_display_get_default_seat(display);
            if seat.is_null() {
                return false;
            }
            if !on {
                gdk_seat_ungrab(seat);
                return true;
            }
            let list = gtk_window_list_toplevels();
            let mut window: *mut c_void = std::ptr::null_mut();
            let mut l = list;
            while !l.is_null() {
                let w = (*l).data;
                if !w.is_null() && gtk_window_is_active(w) != 0 {
                    window = gtk_widget_get_window(w);
                    break;
                }
                l = (*l).next;
            }
            g_list_free(list);
            if window.is_null() {
                return false;
            }
            gdk_seat_grab(seat, window, KEYBOARD, 0, std::ptr::null_mut(), std::ptr::null(), std::ptr::null(), std::ptr::null_mut()) == 0
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn m(ctrl: bool, alt: bool, shift: bool, cmd: bool) -> Mods {
        Mods { ctrl, alt, shift, cmd }
    }

    #[test]
    fn a_macs_shortcuts() {
        let cmd = m(false, false, false, true);
        assert_eq!(verdict(ev::TAB, true, false, cmd, true), Verdict::Take(ev::TAB, true));
        assert_eq!(verdict(ev::SPACE, true, false, cmd, true), Verdict::Take(ev::SPACE, true));
        // ⌘C stays with the page (which sends it like any key)
        assert_eq!(verdict(46, true, false, cmd, true), Verdict::Pass);
        // ⌃Space switches this Mac's input source: kept here
        assert_eq!(verdict(ev::SPACE, true, false, m(true, false, false, false), true), Verdict::Pass);
        assert_eq!(verdict(ev::LEFT, true, false, m(true, false, false, false), true), Verdict::Take(ev::LEFT, true));
        assert_eq!(verdict(ev::K4, true, false, m(false, false, true, true), true), Verdict::Take(ev::K4, true));
        assert_eq!(verdict(ev::LEFTMETA, true, true, cmd, true), Verdict::PassAndSend(ev::LEFTMETA, true));
        assert_eq!(verdict(ev::L, true, false, m(true, true, true, false), true), Verdict::LetGo);
        // ⌃⌘Q locks the Mac, ⌃⌘Space is its emoji: both stay here
        assert_eq!(verdict(ev::Q, true, false, m(true, false, false, true), true), Verdict::Pass);
        assert_eq!(verdict(ev::SPACE, true, false, m(true, false, false, true), true), Verdict::Pass);
    }

    #[test]
    fn a_pcs_shortcuts() {
        let alt = m(false, true, false, false);
        assert_eq!(verdict(ev::TAB, true, false, alt, false), Verdict::Take(ev::TAB, true));
        assert_eq!(verdict(ev::F4, true, false, alt, false), Verdict::Take(ev::F4, true));
        assert_eq!(verdict(ev::ESC, true, false, m(true, false, false, false), false), Verdict::Take(ev::ESC, true));
        assert_eq!(verdict(18, true, false, m(false, false, false, true), false), Verdict::Take(18, true));
        assert_eq!(verdict(18, true, false, alt, false), Verdict::Pass);
        assert_eq!(verdict(ev::L, true, false, m(true, true, true, false), false), Verdict::LetGo);
        // Win+L locks Windows (the hook has the Win key: it locks it itself)
        assert_eq!(verdict(ev::L, true, false, m(false, false, false, true), false), Verdict::LockHere);
    }

    #[test]
    fn keys_of_each_system() {
        assert_eq!(mac_key(0x30), Some((ev::TAB, false)));
        assert_eq!(mac_key(0x37), Some((ev::LEFTMETA, true)));
        assert_eq!(mac_key(0x00), None);
        assert!(mac_modifier_down(0x37, 0x0010_0008));
        assert!(!mac_modifier_down(0x37, 0x0010_0010));
        assert_eq!(windows_key(0x0F, false), Some((ev::TAB, false)));
        assert_eq!(windows_key(0x5B, true), Some((ev::LEFTMETA, true)));
        assert_eq!(windows_key(0x38, false), Some((ev::LEFTALT, true)));
        assert_eq!(windows_key(0x38, true), Some((ev::RIGHTALT, true)));
        assert_eq!(windows_key(0x01, false), Some((ev::ESC, false)));
        assert_eq!(windows_key(0x60, false), None);
    }

    #[test]
    fn taken_keys_go_up_after_letting_go() {
        let sent = std::sync::Arc::new(Mutex::new(Vec::new()));
        let s2 = sent.clone();
        prepare_for_test(Box::new(move |c, d| s2.lock().unwrap().push((c, d))));
        FOCUSED.store(true, Ordering::SeqCst);
        ON.store(true, Ordering::SeqCst);
        decide(ev::LEFTALT, true, true, false);
        assert_eq!(decide(ev::TAB, true, false, false), Verdict::Take(ev::TAB, true));
        ON.store(false, Ordering::SeqCst);
        // the Tab's release, after letting go, is still the Zirah's
        assert_eq!(decide(ev::TAB, false, false, false), Verdict::Take(ev::TAB, false));
        assert_eq!(decide(ev::TAB, false, false, false), Verdict::Pass);
        decide(ev::LEFTALT, false, true, false);
        assert_eq!(*sent.lock().unwrap(), vec![(ev::LEFTALT, true), (ev::TAB, true), (ev::TAB, false)]);

        // Losing the window's focus lets go at once: the Alt sent down goes up
        sent.lock().unwrap().clear();
        ON.store(true, Ordering::SeqCst);
        decide(ev::LEFTALT, true, true, false);
        assert_eq!(decide(ev::TAB, true, false, false), Verdict::Take(ev::TAB, true));
        focused(false);
        assert!(!ON.load(Ordering::SeqCst));
        // (elsewhere, nothing is the Zirah's)
        assert_eq!(decide(ev::TAB, true, false, false), Verdict::Pass);
        assert_eq!(*sent.lock().unwrap(), vec![(ev::LEFTALT, true), (ev::TAB, true), (ev::TAB, false), (ev::LEFTALT, false)]);
        decide(ev::LEFTALT, false, true, false);
    }

    fn prepare_for_test(sink: Sink) {
        let mut s = SHARED.lock().unwrap();
        s.sink = Some(sink);
        s.let_go = None;
        s.taken.clear();
        s.sent.clear();
        s.mods = Mods::default();
    }
}
