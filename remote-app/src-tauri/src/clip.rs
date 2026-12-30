//! This computer's clipboard (text), through each system's own tools: no
//! extra crate, nothing kept. macOS: pbcopy and pbpaste. Windows: PowerShell's
//! Set-Clipboard and Get-Clipboard. Linux: wl-copy/wl-paste on Wayland, else
//! xclip or xsel (whichever is there; without them the clipboard stays local).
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

pub fn read() -> Option<String> {
    #[cfg(target_os = "macos")]
    {
        take(utf8(Command::new("/usr/bin/pbpaste")))
    }
    #[cfg(windows)]
    {
        let mut c = Command::new("powershell");
        c.args(["-NoProfile", "-NonInteractive", "-Command", "[Console]::OutputEncoding=[Text.Encoding]::UTF8; Get-Clipboard -Raw"]);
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
