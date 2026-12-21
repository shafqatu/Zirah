//! zirah-mac-fetch: Zirah for Mac's downloads and disk, on USB Maker's
//! engine (usb-maker/core).
//!
//!   zirah-mac-fetch latest                       the newest release (one line)
//!   zirah-mac-fetch download <folder>            its Apple-silicon image, carrying on
//!                                                 from what's there (lines as it goes)
//!   zirah-mac-fetch inspect <file>               what a file is (one line)
//!   zirah-mac-fetch unpack <file> <disk> <GiB>   checks the image, then unpacks it
//!                                                 into a new disk file that size
//!
//! Every line on stdout is JSON with its kind in "type": stage, progress,
//! release, image, done, failed ({code, message, detail}). The app stops a
//! job by closing stdin (or ending the program): a download carries on later
//! from where it was; an unpacked disk that isn't finished is deleted.
use zirah_usb_core::{download, image, precheck, signed::Keys, FailCode, Failure};
use serde_json::{json, Value};
use std::fs::{self, File};
use std::io::{self, Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::Arc;
use std::time::Instant;

/// Apple's chips run Zirah for arm64
const ARCH: &str = "arm64";
const CHUNK: usize = 4 << 20;

fn say(v: Value) {
    let mut out = io::stdout().lock();
    let _ = writeln!(out, "{v}");
    let _ = out.flush();
}

fn failed(f: &Failure) -> i32 {
    say(json!({"type": "failed", "code": f.code, "message": f.message, "detail": f.detail}));
    1
}

/// Ends the job when the app closes stdin
fn cancel_on_eof() -> Arc<AtomicBool> {
    let cancel = Arc::new(AtomicBool::new(false));
    let c = cancel.clone();
    std::thread::spawn(move || {
        let mut buf = [0u8; 64];
        while matches!(io::stdin().read(&mut buf), Ok(n) if n > 0) {}
        c.store(true, Ordering::SeqCst);
    });
    cancel
}

fn main() {
    let args: Vec<String> = std::env::args().skip(1).collect();
    let code = match args.iter().map(String::as_str).collect::<Vec<_>>().as_slice() {
        ["latest"] => latest(),
        ["download", folder] => fetch(Path::new(folder)),
        ["inspect", file] => inspect(Path::new(file)),
        ["unpack", file, disk, gib] => match gib.parse::<u64>() {
            Ok(g) if (8..=2048).contains(&g) => unpack(Path::new(file), Path::new(disk), g),
            _ => failed(&Failure::new(FailCode::Io, "The disk size must be 8 to 2048 GiB.")),
        },
        _ => {
            eprintln!("usage: zirah-mac-fetch latest | download <folder> | inspect <file> | unpack <file> <disk> <GiB>");
            2
        }
    };
    std::process::exit(code);
}

fn source() -> Result<download::Source, Failure> {
    download::Source::configured().ok_or_else(|| Failure::new(FailCode::Download, "This copy of Zirah for Mac doesn’t know where Zirah is published."))
}

/// The newest release, its list checked against both signatures
fn latest() -> i32 {
    let found = source().and_then(|src| download::latest(&src, &Keys::release()));
    match found {
        Ok(Some(rel)) => {
            let img = rel.image(ARCH);
            say(json!({"type": "release", "version": rel.version, "name": rel.name, "stage": rel.stage, "built": rel.built,
                       "image": img.map(|i| json!({
                           "download": i.files().iter().map(|e| e.size).sum::<u64>(),
                           "size": i.raw.size,
                       }))}));
            0
        }
        Ok(None) => {
            say(json!({"type": "release", "version": null}));
            0
        }
        Err(f) => failed(&f),
    }
}

fn fetch(folder: &Path) -> i32 {
    let cancel = cancel_on_eof();
    let run = || -> Result<PathBuf, Failure> {
        let src = source()?;
        say(json!({"type": "stage", "stage": "list"}));
        let rel = download::latest(&src, &Keys::release())?
            .ok_or_else(|| Failure::new(FailCode::Download, "No Zirah release has been published yet."))?;
        if rel.image(ARCH).is_none() {
            return Err(Failure::new(FailCode::Download, format!("{} has no image for Apple silicon yet.", rel.name)));
        }
        say(json!({"type": "release", "version": rel.version, "name": rel.name, "stage": rel.stage, "built": rel.built}));
        let mut last = Instant::now() - std::time::Duration::from_secs(1);
        download::download(&src, &rel, ARCH, folder, &cancel, &mut |e| match e {
            // At most four progress lines a second
            download::Event::Progress { .. } if last.elapsed().as_millis() < 250 => {}
            e => {
                last = Instant::now();
                say(serde_json::to_value(&e).unwrap_or(Value::Null));
            }
        })
    };
    match run() {
        Ok(path) => {
            say(json!({"type": "done", "path": path}));
            0
        }
        Err(f) => failed(&f),
    }
}

fn describe(info: &image::ImageInfo) -> Value {
    let mut v = serde_json::to_value(info).unwrap_or(Value::Null);
    if let Some(o) = v.as_object_mut() {
        o.insert("type".into(), json!("image"));
        o.insert("signed".into(), json!(info.listed.is_some()));
        o.insert("usable".into(), json!(info.zirah && info.arch.as_deref() == Some(ARCH) && !info.incomplete));
    }
    v
}

fn inspect(file: &Path) -> i32 {
    match image::inspect_with(file, &Keys::release()) {
        Ok(info) => {
            say(describe(&info));
            0
        }
        Err(f) => failed(&f),
    }
}

/// Reads until `buf` is full or the image ends
fn read_full(r: &mut dyn Read, buf: &mut [u8]) -> io::Result<usize> {
    let mut n = 0;
    while n < buf.len() {
        match r.read(&mut buf[n..]) {
            Ok(0) => break,
            Ok(k) => n += k,
            Err(e) if e.kind() == io::ErrorKind::Interrupted => {}
            Err(e) => return Err(e),
        }
    }
    Ok(n)
}

fn unpack(file: &Path, disk: &Path, gib: u64) -> i32 {
    let cancel = cancel_on_eof();
    let part = disk.with_extension("img.part");
    let run = || -> Result<(), Failure> {
        let info = image::inspect_with(file, &Keys::release())?;
        say(describe(&info));
        if !info.zirah {
            return Err(Failure::new(FailCode::ImageUnreadable, "This file isn’t a Zirah image."));
        }
        if info.arch.as_deref() != Some(ARCH) {
            return Err(Failure::new(FailCode::ImageUnreadable, "This Zirah is for Intel and AMD computers, not Apple silicon.")
                .detail(format!("It's for {}.", info.arch.as_deref().unwrap_or("another kind of computer"))));
        }
        if info.incomplete {
            return Err(Failure::new(FailCode::ImageUnreadable, "Some of this image’s parts are missing."));
        }
        // First the image's own checks (each part's SHA-256, or zstd's), so a
        // damaged download never becomes a disk
        let total = precheck::total(&info);
        if total > 0 {
            say(json!({"type": "stage", "stage": "checking"}));
            let mut last = Instant::now();
            precheck::run(&info, &cancel, &mut |done, total| {
                if last.elapsed().as_millis() >= 250 {
                    last = Instant::now();
                    say(json!({"type": "progress", "stage": "checking", "done": done, "total": total}));
                }
            })?;
        }
        say(json!({"type": "stage", "stage": "unpacking"}));
        let io_err = |what: &str, e: io::Error| Failure::new(FailCode::Io, format!("Zirah’s disk couldn’t be {what}")).detail(e.to_string());
        let mut src = image::open_reader(&info).map_err(|e| io_err("read", e))?;
        let mut out = File::create(&part).map_err(|e| io_err("made", e))?;
        let mut buf = vec![0u8; CHUNK];
        let mut done: u64 = 0;
        let mut last = Instant::now();
        loop {
            if cancel.load(Ordering::SeqCst) {
                return Err(Failure::new(FailCode::Cancelled, "Stopped."));
            }
            let n = read_full(&mut *src, &mut buf).map_err(|e| io_err("unpacked", e))?;
            if n == 0 {
                break;
            }
            // Blocks of zeros are left as holes: the disk file takes only what Zirah uses
            if buf[..n].iter().all(|&b| b == 0) {
                out.seek(SeekFrom::Current(n as i64)).map_err(|e| io_err("written", e))?;
            } else {
                out.write_all(&buf[..n]).map_err(|e| io_err("written", e))?;
            }
            done += n as u64;
            if last.elapsed().as_millis() >= 250 {
                last = Instant::now();
                say(json!({"type": "progress", "stage": "unpacking", "done": done, "total": info.size}));
            }
        }
        if info.size > 0 && done != info.size {
            return Err(Failure::new(FailCode::ImageUnreadable, "The image ended early.")
                .detail(format!("{done} of {} bytes", info.size)));
        }
        // Room to grow: Zirah widens its own partition to the end at its first start
        out.set_len(done.max(gib << 30)).map_err(|e| io_err("made", e))?;
        out.sync_all().map_err(|e| io_err("saved", e))?;
        drop(out);
        fs::rename(&part, disk).map_err(|e| io_err("saved", e))?;
        Ok(())
    };
    match run() {
        Ok(()) => {
            say(json!({"type": "done", "path": disk}));
            0
        }
        Err(f) => {
            let _ = fs::remove_file(&part);
            failed(&f)
        }
    }
}
