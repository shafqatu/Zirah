//! The same engine from a terminal, for tests and scripts:
//!
//!   zirah-usb-maker list                 the sticks the window would show
//!   zirah-usb-maker inspect IMAGE        what an image is
//!   zirah-usb-maker check IMAGE          read it through, as before erasing
//!   zirah-usb-maker write IMAGE DISK     write and check (DISK as `list` names it)
//!   zirah-usb-maker latest               the newest Zirah release
//!   zirah-usb-maker download [ARCH]      download it into Downloads/Zirah
//!   zirah-usb-maker licences             its licence and every third-party notice
//!
//! `write` asks you to type the stick's short name, like the window does,
//! unless the target is a test target (ZIRAH_USB_TEST_TARGET).

use zirah_usb_core::write::{self, Event, Job, Stage};
use zirah_usb_core::{disks, human_size, image, precheck};
use std::io::{BufRead, IsTerminal, Write};
use std::sync::atomic::AtomicBool;

const USAGE: &str = "Usage:
  zirah-usb-maker                        open the window
  zirah-usb-maker list                   list the USB sticks it may write
  zirah-usb-maker inspect IMAGE          say what an image is (a Zirah image, an ISO…)
                                          (for a split image, any of its parts)
  zirah-usb-maker check IMAGE            read it through, as before anything is erased
  zirah-usb-maker write IMAGE DISK [--allow-large] [--no-verify]
                                          write IMAGE to DISK and check it
  zirah-usb-maker latest                 the newest Zirah release (its list checked)
  zirah-usb-maker download [x86-64|arm64] [--to DIR]
                                          download it, carrying on from what's there
  zirah-usb-maker licences               its licence (GPL 3 or later) and the notices
                                          of the fonts and Rust crates in it
Testing: ZIRAH_USB_TEST_TARGET=/path/file.img lists that file as a stick named \"test\".
         ZIRAH_USB_ALLOW_DISK_IMAGES=1 also lists attached disk images (macOS) and loop
         devices (Linux), which `write` accepts with --confirm NAME instead of typing.";

/// Returns Some(exit code) when the arguments asked for a command.
pub fn run(args: &[String]) -> Option<i32> {
    let cmd = args.get(1)?.as_str();
    // Arguments macOS adds when an app is opened from Finder.
    if cmd.starts_with("-psn_") {
        return None;
    }
    Some(match cmd {
        "list" => list(),
        "inspect" => match args.get(2) {
            Some(p) => inspect(p),
            None => usage(),
        },
        "check" => match args.get(2) {
            Some(p) => check_cmd(p),
            None => usage(),
        },
        "write" => match (args.get(2), args.get(3)) {
            (Some(img), Some(disk)) => write_cmd(img, disk, &args[4..]),
            _ => usage(),
        },
        "latest" => latest_cmd(),
        "download" => download_cmd(&args[2..]),
        "licences" | "licenses" | "--licences" | "--licenses" => {
            // (quietly stops when the reader goes away: `| head`)
            let _ = writeln!(std::io::stdout().lock(), "{LICENCE}\n\n{NOTICES}");
            0
        }
        "-h" | "--help" | "help" => {
            println!("{USAGE}");
            0
        }
        _ => usage(),
    })
}

/// Carried in the program itself, so the .exe on its own has them too
/// (the bundles also have them as files: LICENSE.txt, THIRD-PARTY-NOTICES.txt).
const LICENCE: &str = include_str!("../../../LICENSE");
/// Written by scripts/notices.py (build.rs puts a stand-in until then).
const NOTICES: &str = include_str!("../THIRD-PARTY-NOTICES.txt");

fn usage() -> i32 {
    eprintln!("{USAGE}");
    2
}

fn list() -> i32 {
    match disks::list() {
        Ok(list) if list.is_empty() => {
            println!("No USB sticks or other removable disks are plugged in.");
            0
        }
        Ok(list) => {
            for d in list {
                println!("{:<14} {:<32} {:>8}  {}", d.short_name, d.name, human_size(d.size), d.bus);
                for v in &d.volumes {
                    let used = v.used.map(|u| format!(", {} used", human_size(u))).unwrap_or_default();
                    println!("{:<14}   {} {}{}{}", "", if v.label.is_empty() { "(no name)" } else { &v.label }, v.fs, used, v.mount.as_ref().map(|m| format!(" at {m}")).unwrap_or_default());
                }
            }
            0
        }
        Err(e) => {
            eprintln!("{e}");
            1
        }
    }
}

fn inspect(path: &str) -> i32 {
    match image::inspect(std::path::Path::new(path)) {
        Ok(info) => {
            println!("{}", serde_json::to_string_pretty(&info).unwrap_or_default());
            if info.incomplete {
                eprintln!("This image looks incomplete, or is still being built.");
                return 1;
            }
            0
        }
        Err(e) => {
            eprintln!("{e}");
            1
        }
    }
}

/// The check before erasing, with a progress line. 0 when it passed.
fn precheck_image(path: &str) -> i32 {
    let info = match image::inspect(std::path::Path::new(path)) {
        Ok(i) => i,
        Err(e) => {
            eprintln!("{e}");
            return 1;
        }
    };
    if info.incomplete {
        eprintln!("This image looks incomplete, or is still being built.");
        return 1;
    }
    let what = match info.precheck {
        image::Precheck::None => return 0,
        image::Precheck::Hashes => "Checking every file against its description",
        image::Precheck::Unpack => "Reading it through",
    };
    let signed = info.listed.as_ref().map(|l| l.signed).unwrap_or(false);
    let mut emit = |done: u64, total: u64| {
        print!("\r{what}{} {:>3}%   ", if signed { " (signed by Zirah)" } else { "" }, done * 100 / total.max(1));
        let _ = std::io::stdout().flush();
    };
    emit(0, precheck::total(&info));
    match precheck::run(&info, &AtomicBool::new(false), &mut emit) {
        Ok(()) => {
            println!("\r{what}{}: all {} there and intact.", if signed { " (signed by Zirah)" } else { "" }, human_size(info.size));
            0
        }
        Err(f) => {
            println!();
            eprintln!("{f}");
            1
        }
    }
}

fn check_cmd(path: &str) -> i32 {
    precheck_image(path)
}

#[cfg(feature = "download")]
fn latest_cmd() -> i32 {
    use zirah_usb_core::download::{self, Source};
    let Some(src) = Source::configured() else {
        eprintln!("This build doesn’t know where Zirah releases are (build it with ZIRAH_RELEASES_REPO=owner/repo).");
        return 1;
    };
    match download::latest(&src, &zirah_usb_core::signed::Keys::release()) {
        Ok(None) => {
            println!("No Zirah release is published yet.");
            0
        }
        Ok(Some(r)) => {
            println!("{} ({}), its list signed by Zirah:", r.name, r.tag);
            match r.stage.as_deref() {
                Some("beta") => println!("  A beta: things may still change or break, so keep a copy of anything important."),
                Some("rc") => println!("  A release candidate: nearly finished, but things may still change."),
                _ => {}
            }
            if r.from.why != download::Why::Release {
                println!("  {}.", r.from.words);
            }
            for i in &r.images {
                let files = i.files();
                let what = if i.iso.is_some() { "an .iso" } else if files.len() > 1 { "split" } else { "one file" };
                let what = if files.len() > 1 { format!("{what}, {} parts", files.len()) } else { what.to_string() };
                let size: u64 = files.iter().map(|e| e.size).sum();
                println!("  {:<7} {} to download ({what}), {} on the stick", i.arch, human_size(size), human_size(i.image_size()));
                if let Some(p) = r.sources.get(&i.arch).filter(|p| p.why != download::Why::Release) {
                    println!("          {}", p.words);
                }
            }
            0
        }
        Err(f) => {
            eprintln!("{f}");
            1
        }
    }
}

#[cfg(feature = "download")]
fn download_cmd(args: &[String]) -> i32 {
    use zirah_usb_core::download::{self, Event as D, Source};
    let Some(src) = Source::configured() else {
        eprintln!("This build doesn’t know where Zirah releases are (build it with ZIRAH_RELEASES_REPO=owner/repo).");
        return 1;
    };
    let arch = args.iter().find(|a| !a.starts_with("--") && args.windows(2).all(|w| !(w[0] == "--to" && &w[1] == *a))).cloned().unwrap_or_else(|| "x86-64".into());
    let root = args.windows(2).find(|w| w[0] == "--to").map(|w| std::path::PathBuf::from(&w[1])).unwrap_or_else(download::folder);
    let rel = match download::latest(&src, &zirah_usb_core::signed::Keys::release()) {
        Ok(Some(r)) => r,
        Ok(None) => {
            eprintln!("No Zirah release is published yet.");
            return 1;
        }
        Err(f) => {
            eprintln!("{f}");
            return 1;
        }
    };
    let mut emit = |e: D| match e {
        D::Progress { done, total, rate, part, parts } => {
            print!("\rDownloading {} · part {part} of {parts} · {:>3}% · {} of {} · {:.1} MB/s   ", rel.name, done * 100 / total.max(1), human_size(done), human_size(total), rate / 1e6);
            let _ = std::io::stdout().flush();
        }
        D::Stage { stage: download::Stage::Checking } => {
            print!("\rChecking every part against Zirah’s signed list…                                  ");
            let _ = std::io::stdout().flush();
        }
        D::Source(p) => println!("\r{}.                                                            ", p.words),
        _ => {}
    };
    match download::download(&src, &rel, &arch, &root, &AtomicBool::new(false), &mut emit) {
        Ok(p) => {
            println!("\rDownloaded and checked: {}                                         ", p.display());
            0
        }
        Err(f) => {
            println!();
            eprintln!("{f}");
            1
        }
    }
}

#[cfg(not(feature = "download"))]
fn latest_cmd() -> i32 {
    eprintln!("This build can’t download.");
    1
}

#[cfg(not(feature = "download"))]
fn download_cmd(_: &[String]) -> i32 {
    latest_cmd()
}

fn write_cmd(img: &str, wanted: &str, flags: &[String]) -> i32 {
    let list = match disks::list() {
        Ok(l) => l,
        Err(e) => {
            eprintln!("{e}");
            return 1;
        }
    };
    let Some(disk) = list.into_iter().find(|d| disks::confirm_matches(wanted, &d.short_name) || d.id == wanted) else {
        eprintln!("{wanted} isn’t a USB stick this computer can see. `zirah-usb-maker list` shows them.");
        return 1;
    };
    // Disk images and loop devices (listed only with ZIRAH_USB_ALLOW_DISK_IMAGES=1)
    // stand in for sticks in tests, so they may be confirmed with --confirm.
    let test_device = disk.bus.starts_with("Disk image") || disk.bus.starts_with("Loop device");
    let scripted = flags.windows(2).find(|w| w[0] == "--confirm").map(|w| w[1].clone());
    let typed = if disk.test {
        disk.short_name.clone()
    } else if let (true, Some(name)) = (test_device, scripted) {
        name
    } else {
        if !std::io::stdin().is_terminal() {
            eprintln!("Writing a real stick needs a person at a terminal to confirm. Nothing was written.");
            return 1;
        }
        println!("About to ERASE {} ({}, {}) and write {img}.", disk.display_id, disk.name, human_size(disk.size));
        for v in &disk.volumes {
            println!("  Now on it: {} {} {}", v.label, v.fs, v.used.map(|u| format!("{} used", human_size(u))).unwrap_or_default());
        }
        print!("Type {} to erase it, or anything else to stop: ", disk.short_name);
        let _ = std::io::stdout().flush();
        let mut line = String::new();
        let _ = std::io::stdin().lock().read_line(&mut line);
        line.trim().to_string()
    };
    // As the window does: nothing is erased until the image has been read through.
    if precheck_image(img) != 0 {
        eprintln!("Nothing was erased.");
        return 1;
    }
    let job = Job {
        image: img.into(),
        disk,
        typed,
        allow_large: flags.iter().any(|f| f == "--allow-large"),
        verify: !flags.iter().any(|f| f == "--no-verify"),
    };
    let cancel = AtomicBool::new(false);
    let mut last_stage = None;
    let mut emit = |e: Event| match e {
        Event::Stage { stage } => {
            if last_stage.is_some() {
                println!();
            }
            last_stage = Some(stage);
            print!(
                "{}",
                match stage {
                    Stage::Permission => "Asking for permission…",
                    Stage::Preparing => "Getting the stick ready…",
                    Stage::Writing => "Writing…",
                    Stage::Verifying => "Checking…",
                    Stage::Ejecting => "Ejecting…",
                }
            );
            let _ = std::io::stdout().flush();
        }
        Event::Progress { done, total, rate, .. } => {
            print!("\r{:<10} {:>3}%  {} of {}  {:.0} MB/s   ", if last_stage == Some(Stage::Verifying) { "Checking" } else { "Writing" }, done * 100 / total.max(1), human_size(done), human_size(total), rate / 1e6);
            let _ = std::io::stdout().flush();
        }
        _ => {}
    };
    match write::run(&job, &cancel, &mut emit) {
        Ok(s) => {
            println!();
            println!("Done: {} bytes written{}. SHA-256 {}", s.bytes, if s.verified { " and checked" } else { " (not checked)" }, s.sha256);
            0
        }
        Err(f) => {
            println!();
            eprintln!("{f}");
            1
        }
    }
}
