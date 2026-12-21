// Zirah USB Maker: the window (ui/) and its commands. The engine that finds
// sticks, writes and verifies is zirah-usb-core (../core).
#![cfg_attr(not(debug_assertions), windows_subsystem = "windows")]

mod cli;

use zirah_usb_core::write::{self, Event, Job};
use zirah_usb_core::{disks, image, precheck, FailCode, Failure};
use serde::Serialize;
use std::collections::HashMap;
use std::sync::atomic::{AtomicBool, Ordering};
use std::sync::{Arc, Mutex};
use tauri::{AppHandle, Emitter, State};

const THEMES: &[&str] = &["Frosted", "Glass", "Gel", "Unix Classic", "Gray Classic", "Mono"];

#[derive(Default)]
struct Writer {
    cancel: Mutex<Option<Arc<AtomicBool>>>,
}

/// The check before erasing: the one running, and the images that passed
/// (by their files' sizes and change times, so a changed part is checked again).
#[derive(Default)]
struct Prechecks {
    running: Mutex<Option<Arc<AtomicBool>>>,
    passed: Mutex<HashMap<String, Vec<(u64, u64)>>>,
}

#[derive(Default)]
struct Downloader {
    cancel: Mutex<Option<Arc<AtomicBool>>>,
}

#[derive(Serialize, Clone)]
#[serde(tag = "type", rename_all = "camelCase")]
enum PrecheckEvent {
    Progress { path: String, done: u64, total: u64 },
    Passed { path: String },
    Failed { path: String, failure: Failure },
}

#[derive(Serialize)]
#[serde(rename_all = "camelCase")]
struct AppInfo {
    version: String,
    computer: &'static str,
    theme: String,
    /// Whether Zirah releases can be downloaded (this build knows where
    /// they're published).
    releases: bool,
    /// The kind of Zirah this computer runs: "x86-64" or "arm64". Any Mac
    /// gets "x86-64" (Zirah doesn't start on Apple's own chips), so the
    /// stick is most likely for a PC.
    arch: &'static str,
    /// Where downloads go (Downloads/Zirah).
    downloads: String,
    /// ZIRAH_USB_AUTOTEST_IMAGE: go through the flow by itself, then quit.
    autotest: Option<String>,
}

fn computer() -> &'static str {
    if cfg!(windows) {
        "Windows"
    } else if cfg!(target_os = "macos") {
        "macOS"
    } else {
        "Linux"
    }
}

/// ZIRAH_THEME, else the Zirah desktop's theme when running on Zirah
/// (~/.config/zirah/shell.json), else Frosted.
fn theme() -> String {
    if let Ok(t) = std::env::var("ZIRAH_THEME") {
        if THEMES.contains(&t.as_str()) {
            return t;
        }
    }
    let config = std::env::var_os("XDG_CONFIG_HOME")
        .map(std::path::PathBuf::from)
        .or_else(|| std::env::var_os("HOME").map(|h| std::path::PathBuf::from(h).join(".config")));
    if let Some(dir) = config {
        if let Ok(text) = std::fs::read_to_string(dir.join("zirah/shell.json")) {
            if let Ok(v) = serde_json::from_str::<serde_json::Value>(&text) {
                if let Some(t) = v.get("theme").and_then(|t| t.as_str()).filter(|t| THEMES.contains(t)) {
                    return t.to_string();
                }
            }
        }
    }
    "Frosted".into()
}

#[tauri::command]
fn app_info(app: AppHandle) -> AppInfo {
    AppInfo {
        version: app.package_info().version.to_string(),
        computer: computer(),
        theme: theme(),
        releases: releases_source().is_some(),
        arch: if cfg!(target_arch = "aarch64") && !cfg!(target_os = "macos") { "arm64" } else { "x86-64" },
        downloads: downloads_folder(),
        autotest: std::env::var("ZIRAH_USB_AUTOTEST_IMAGE").ok(),
    }
}

#[tauri::command]
async fn inspect_image(path: String) -> Result<image::ImageInfo, Failure> {
    tauri::async_runtime::spawn_blocking(move || image::inspect(std::path::Path::new(&path)))
        .await
        .map_err(|e| Failure::new(FailCode::Io, "The image couldn’t be read.").detail(e.to_string()))?
}

#[cfg(feature = "download")]
fn releases_source() -> Option<zirah_usb_core::download::Source> {
    zirah_usb_core::download::Source::configured()
}
#[cfg(not(feature = "download"))]
fn releases_source() -> Option<()> {
    None
}
#[cfg(feature = "download")]
fn downloads_folder() -> String {
    zirah_usb_core::download::folder().display().to_string()
}
#[cfg(not(feature = "download"))]
fn downloads_folder() -> String {
    String::new()
}

/// Reads the chosen image through in the background ("usb-precheck"
/// events). A newer choice stops an older check.
#[tauri::command]
fn start_precheck(app: AppHandle, checks: State<Prechecks>, path: String) -> Result<(), Failure> {
    let cancel = Arc::new(AtomicBool::new(false));
    if let Some(old) = checks.running.lock().unwrap().replace(cancel.clone()) {
        old.store(true, Ordering::SeqCst);
    }
    std::thread::spawn(move || {
        let emit = |e: PrecheckEvent| {
            let _ = app.emit("usb-precheck", e);
        };
        let info = match image::inspect(std::path::Path::new(&path)) {
            Ok(i) => i,
            Err(failure) => return emit(PrecheckEvent::Failed { path, failure }),
        };
        let stamp = write::file_stamp(&info);
        let mut last = std::time::Instant::now();
        let total = precheck::total(&info);
        emit(PrecheckEvent::Progress { path: path.clone(), done: 0, total });
        let result = precheck::run(&info, &cancel, &mut |done, total| {
            if last.elapsed().as_millis() >= 200 {
                last = std::time::Instant::now();
                emit(PrecheckEvent::Progress { path: path.clone(), done, total });
            }
        });
        if cancel.load(Ordering::SeqCst) {
            return;
        }
        match result {
            Ok(()) => {
                if let (Some(state), Some(stamp)) = (tauri::Manager::try_state::<Prechecks>(&app), stamp) {
                    state.passed.lock().unwrap().insert(info.path.clone(), stamp);
                }
                emit(PrecheckEvent::Passed { path })
            }
            Err(failure) => emit(PrecheckEvent::Failed { path, failure }),
        }
    });
    Ok(())
}

/// The newest release, its list checked against both of Zirah's keys, and
/// a download of it that was started and not finished.
#[cfg(feature = "download")]
#[tauri::command]
async fn release_info() -> Result<serde_json::Value, Failure> {
    use zirah_usb_core::download;
    let Some(src) = download::Source::configured() else { return Ok(serde_json::Value::Null) };
    tauri::async_runtime::spawn_blocking(move || {
        let rel = download::latest(&src, &zirah_usb_core::signed::Keys::release())?;
        let pending = download::pending(&download::folder());
        Ok(serde_json::json!({ "release": rel, "pending": pending }))
    })
    .await
    .map_err(|e| Failure::new(FailCode::Io, "Zirah’s releases couldn’t be looked up.").detail(e.to_string()))?
}

/// Downloads `arch`'s image of the newest release ("usb-download" events).
/// The signed list is fetched afresh first.
#[cfg(feature = "download")]
#[tauri::command]
fn start_download(app: AppHandle, dl: State<Downloader>, arch: String) -> Result<(), Failure> {
    use zirah_usb_core::download::{self, Event as D, Stage};
    let src = download::Source::configured().ok_or_else(|| Failure::new(FailCode::Download, "This build can’t download Zirah."))?;
    let mut slot = dl.cancel.lock().unwrap();
    if slot.is_some() {
        return Err(Failure::new(FailCode::Download, "Zirah is being downloaded already."));
    }
    let cancel = Arc::new(AtomicBool::new(false));
    *slot = Some(cancel.clone());
    drop(slot);
    std::thread::spawn(move || {
        let mut emit = |e: D| {
            let _ = app.emit("usb-download", &e);
        };
        emit(D::Stage { stage: Stage::List });
        let result = download::latest(&src, &zirah_usb_core::signed::Keys::release()).and_then(|rel| {
            let rel = rel.ok_or_else(|| Failure::new(FailCode::Download, "No Zirah release is published yet."))?;
            download::download(&src, &rel, &arch, &download::folder(), &cancel, &mut emit)
        });
        if let Some(state) = tauri::Manager::try_state::<Downloader>(&app) {
            *state.cancel.lock().unwrap() = None;
        }
        let _ = app.emit(
            "usb-download",
            match result {
                Ok(p) => D::Done { path: p.display().to_string() },
                Err(f) => D::Failed(f),
            },
        );
    });
    Ok(())
}

#[cfg(feature = "download")]
#[tauri::command]
fn cancel_download(dl: State<Downloader>) {
    if let Some(c) = dl.cancel.lock().unwrap().as_ref() {
        c.store(true, Ordering::SeqCst);
    }
}

/// Deletes a download's files from Downloads/Zirah (only the files it made).
#[cfg(feature = "download")]
#[tauri::command]
fn delete_download(dl: State<Downloader>, version: String) -> Result<(), Failure> {
    if dl.cancel.lock().unwrap().is_some() {
        return Err(Failure::new(FailCode::Download, "Stop the download first."));
    }
    zirah_usb_core::download::delete(&zirah_usb_core::download::folder(), &version);
    Ok(())
}

#[cfg(not(feature = "download"))]
#[tauri::command]
async fn release_info() -> Result<serde_json::Value, Failure> {
    Ok(serde_json::Value::Null)
}
#[cfg(not(feature = "download"))]
#[tauri::command]
fn start_download(_arch: String) -> Result<(), Failure> {
    Err(Failure::new(FailCode::Download, "This build can’t download Zirah."))
}
#[cfg(not(feature = "download"))]
#[tauri::command]
fn cancel_download() {}
#[cfg(not(feature = "download"))]
#[tauri::command]
fn delete_download(_version: String) -> Result<(), Failure> {
    Ok(())
}

#[tauri::command]
async fn list_disks() -> Result<Vec<disks::Disk>, Failure> {
    tauri::async_runtime::spawn_blocking(disks::list)
        .await
        .map_err(|e| Failure::new(FailCode::Io, "The USB sticks couldn’t be listed.").detail(e.to_string()))?
}

/// Starts writing on its own thread; progress and the result arrive as
/// "usb-write" events.
#[tauri::command]
fn start_write(app: AppHandle, writer: State<Writer>, checks: State<Prechecks>, job: Job) -> Result<(), Failure> {
    let mut slot = writer.cancel.lock().unwrap();
    if slot.is_some() {
        return Err(Failure::new(FailCode::Io, "A stick is being written already."));
    }
    // The cheap checks happen here, so mistakes show at once.
    let info = write::check(&job)?;
    // Nothing is erased until the image has been read through (unchanged since).
    if info.precheck != image::Precheck::None {
        let stamp = write::file_stamp(&info);
        if stamp.is_none() || checks.passed.lock().unwrap().get(&info.path) != stamp.as_ref() {
            return Err(Failure::new(FailCode::ImageChanged, "The image hasn’t been checked yet, or it changed after its check. Choose it again. Nothing was erased."));
        }
    }
    let cancel = Arc::new(AtomicBool::new(false));
    *slot = Some(cancel.clone());
    drop(slot);
    std::thread::spawn(move || {
        let mut emit = |e: Event| {
            let _ = app.emit("usb-write", &e);
        };
        #[cfg(windows)]
        let result = zirah_usb_core::helper::run_elevated(&job, &cancel, &mut emit);
        #[cfg(not(windows))]
        let result = write::run(&job, &cancel, &mut emit);
        let last = match result {
            Ok(summary) => Event::Done(summary),
            Err(failure) => Event::Failed(failure),
        };
        if let Some(state) = tauri::Manager::try_state::<Writer>(&app) {
            *state.cancel.lock().unwrap() = None;
        }
        let _ = app.emit("usb-write", &last);
    });
    Ok(())
}

#[tauri::command]
fn cancel_write(writer: State<Writer>) {
    if let Some(c) = writer.cancel.lock().unwrap().as_ref() {
        c.store(true, Ordering::SeqCst);
    }
}

/// Opens a stick's volume in the file manager, so people can check what's on
/// it before erasing. Only mount points of listed sticks are accepted.
#[tauri::command]
fn show_files(path: String) -> Result<(), Failure> {
    let listed = disks::list()?
        .iter()
        .any(|d| d.volumes.iter().any(|v| v.mount.as_deref() == Some(path.as_str())));
    if !listed {
        return Err(Failure::new(FailCode::Io, "That isn’t on a listed stick."));
    }
    let opener = if cfg!(windows) {
        "explorer"
    } else if cfg!(target_os = "macos") {
        "open"
    } else {
        "xdg-open"
    };
    std::process::Command::new(opener)
        .arg(&path)
        .spawn()
        .map(|_| ())
        .map_err(|e| Failure::io("The files couldn’t be shown", &e))
}

#[tauri::command]
fn autotest_finish(app: AppHandle, ok: bool, message: String) {
    if std::env::var_os("ZIRAH_USB_AUTOTEST_IMAGE").is_none() {
        return;
    }
    println!("autotest {}: {message}", if ok { "passed" } else { "FAILED" });
    app.exit(if ok { 0 } else { 1 });
}

fn main() {
    let args: Vec<String> = std::env::args().collect();
    #[cfg(windows)]
    if args.get(1).map(|a| a == "--helper").unwrap_or(false) {
        std::process::exit(zirah_usb_core::helper::helper_main(&args[2..]));
    }
    if let Some(code) = cli::run(&args) {
        std::process::exit(code);
    }

    tauri::Builder::default()
        .plugin(tauri_plugin_dialog::init())
        .manage(Writer::default())
        .manage(Prechecks::default())
        .manage(Downloader::default())
        .invoke_handler(tauri::generate_handler![
            app_info,
            inspect_image,
            start_precheck,
            release_info,
            start_download,
            cancel_download,
            delete_download,
            list_disks,
            start_write,
            cancel_write,
            show_files,
            autotest_finish
        ])
        .run(tauri::generate_context!())
        .expect("Zirah USB Maker couldn’t start");
}
