//! On Windows, writing a disk needs an administrator. Rather than run the
//! whole app (and its web view) elevated, the app starts a short-lived copy of
//! itself as administrator, only when the person presses Erase and write:
//!
//!   zirah-usb-maker.exe --helper \\.\pipe\zirah-usb-<pid>-<nonce> <job>
//!
//! The helper checks everything again (the typed name, the stick's
//! fingerprint, the image), writes and verifies, and reports progress as JSON
//! lines over a named pipe; a second pipe carries "cancel". The job travels
//! as hex-encoded JSON on the command line.

use crate::write::Job;

pub fn encode_job(job: &Job) -> String {
    serde_json::to_vec(job).unwrap_or_default().iter().map(|b| format!("{b:02x}")).collect()
}

pub fn decode_job(s: &str) -> Option<Job> {
    if s.len() % 2 != 0 {
        return None;
    }
    let bytes: Option<Vec<u8>> = (0..s.len()).step_by(2).map(|i| u8::from_str_radix(s.get(i..i + 2)?, 16).ok()).collect();
    serde_json::from_slice(&bytes?).ok()
}

#[cfg(windows)]
pub use self::win::{helper_main, run_elevated};

#[cfg(windows)]
mod win {
    use super::{decode_job, encode_job};
    use crate::platform::windows::ffi::*;
    use crate::platform::windows::{is_elevated, open, wide, Handle};
    use crate::write::{self, Event, Job, Stage, Summary};
    use crate::{FailCode, Failure};
    use std::fs::{File, OpenOptions};
    use std::io::{BufRead, BufReader, Write};
    use std::os::windows::io::{FromRawHandle, RawHandle};
    use std::ptr::{null, null_mut};
    use std::sync::atomic::{AtomicBool, Ordering};
    use std::sync::Arc;
    use std::time::{Duration, SystemTime, UNIX_EPOCH};

    const PREFIX: &str = r"\\.\pipe\zirah-usb-";

    fn create_pipe(name: &str, direction: u32) -> Result<Handle, Failure> {
        let w = wide(name);
        let h = unsafe { CreateNamedPipeW(w.as_ptr(), direction | FILE_FLAG_FIRST_PIPE_INSTANCE, PIPE_REJECT_REMOTE_CLIENTS, 1, 65536, 65536, 0, null()) };
        if h == INVALID_HANDLE_VALUE {
            return Err(Failure::new(FailCode::Io, "The writer couldn’t be started.").detail(format!("pipe: error {}", unsafe { GetLastError() })));
        }
        Ok(Handle(h))
    }

    fn connect(h: &Handle) -> bool {
        unsafe { ConnectNamedPipe(h.0, null_mut()) != 0 || GetLastError() == ERROR_PIPE_CONNECTED }
    }

    /// Runs the job in an elevated helper (or right here, if this process is
    /// elevated already), passing its progress to `emit`.
    pub fn run_elevated(job: &Job, cancel: &AtomicBool, emit: &mut dyn FnMut(Event)) -> Result<Summary, Failure> {
        if is_elevated() || job.disk.test {
            return write::run(job, cancel, emit);
        }
        write::check(job)?;
        let nonce = SystemTime::now().duration_since(UNIX_EPOCH).map(|d| d.as_nanos()).unwrap_or(0);
        let base = format!("{PREFIX}{}-{nonce:x}", unsafe { GetCurrentProcessId() });
        let events = create_pipe(&format!("{base}-ev"), PIPE_ACCESS_INBOUND)?;
        let control = create_pipe(&format!("{base}-ctl"), PIPE_ACCESS_OUTBOUND)?;

        emit(Event::Stage { stage: Stage::Permission });
        let exe = std::env::current_exe().map_err(|e| Failure::io("The writer couldn’t be started", &e))?;
        let verb = wide("runas");
        let file = wide(&exe.display().to_string());
        let params = wide(&format!("--helper {base} {}", encode_job(job)));
        let mut info: SHELLEXECUTEINFOW = unsafe { std::mem::zeroed() };
        info.cbSize = std::mem::size_of::<SHELLEXECUTEINFOW>() as u32;
        info.fMask = SEE_MASK_NOCLOSEPROCESS;
        info.lpVerb = verb.as_ptr();
        info.lpFile = file.as_ptr();
        info.lpParameters = params.as_ptr();
        info.nShow = SW_HIDE;
        if unsafe { ShellExecuteExW(&mut info) } == 0 {
            let e = unsafe { GetLastError() };
            return Err(if e == ERROR_CANCELLED {
                Failure::new(FailCode::Permission, "Permission wasn’t given, so nothing was written.")
            } else {
                Failure::new(FailCode::Io, "The writer couldn’t be started.").detail(format!("error {e}"))
            });
        }
        let process = Handle(info.hProcess);

        // If the helper ends before connecting, connect to our own pipes so
        // the waits below end too.
        let connected = Arc::new(AtomicBool::new(false));
        let exited_early = Arc::new(AtomicBool::new(false));
        {
            let (connected, exited_early, base, ph) = (connected.clone(), exited_early.clone(), base.clone(), process.0);
            std::thread::spawn(move || loop {
                if connected.load(Ordering::SeqCst) {
                    break;
                }
                if unsafe { WaitForSingleObject(ph, 200) } == WAIT_OBJECT_0 {
                    exited_early.store(true, Ordering::SeqCst);
                    let _ = open(&format!("{base}-ev"), GENERIC_WRITE, 0);
                    let _ = open(&format!("{base}-ctl"), GENERIC_READ, 0);
                    break;
                }
            });
        }
        let ok = connect(&events) && connect(&control);
        connected.store(true, Ordering::SeqCst);
        if !ok || exited_early.load(Ordering::SeqCst) {
            let mut code = 0u32;
            unsafe { GetExitCodeProcess(process.0, &mut code) };
            return Err(Failure::new(FailCode::Io, "The writer stopped before it began. Nothing was written.").detail(format!("exit code {code}")));
        }

        let events = unsafe { File::from_raw_handle(events.into_raw() as RawHandle) };
        let mut control = unsafe { File::from_raw_handle(control.into_raw() as RawHandle) };
        let finished = AtomicBool::new(false);
        let mut result: Option<Result<Summary, Failure>> = None;
        std::thread::scope(|s| {
            // Passes a Stop on to the helper.
            let finished = &finished;
            s.spawn(move || {
                let mut sent = false;
                while !finished.load(Ordering::SeqCst) {
                    std::thread::sleep(Duration::from_millis(100));
                    if !sent && cancel.load(Ordering::SeqCst) {
                        sent = true;
                        let _ = control.write_all(b"cancel\n");
                        let _ = control.flush();
                    }
                }
            });
            for line in BufReader::new(events).lines() {
                let Ok(line) = line else { break };
                match serde_json::from_str::<Event>(&line) {
                    Ok(Event::Done(summary)) => result = Some(Ok(summary)),
                    Ok(Event::Failed(f)) => result = Some(Err(f)),
                    Ok(e) => emit(e),
                    Err(_) => {}
                }
            }
            finished.store(true, Ordering::SeqCst);
        });
        unsafe { WaitForSingleObject(process.0, 10_000) };
        result.unwrap_or_else(|| Err(Failure::new(FailCode::Io, "The writer stopped unexpectedly. The stick may be incomplete; write it again.")))
    }

    fn open_pipe(name: &str, write: bool) -> Option<File> {
        for _ in 0..50 {
            let r = if write { OpenOptions::new().write(true).open(name) } else { OpenOptions::new().read(true).open(name) };
            if let Ok(f) = r {
                return Some(f);
            }
            std::thread::sleep(Duration::from_millis(100));
        }
        None
    }

    /// The elevated side. Returns the process exit code.
    pub fn helper_main(args: &[String]) -> i32 {
        let (Some(base), Some(encoded)) = (args.first(), args.get(1)) else { return 2 };
        if !base.starts_with(PREFIX) {
            return 2;
        }
        let Some(job) = decode_job(encoded) else { return 2 };
        let Some(mut out) = open_pipe(&format!("{base}-ev"), true) else { return 3 };
        let Some(control) = open_pipe(&format!("{base}-ctl"), false) else { return 3 };
        let cancel = Arc::new(AtomicBool::new(false));
        {
            let cancel = cancel.clone();
            std::thread::spawn(move || {
                for line in BufReader::new(control).lines() {
                    match line {
                        Ok(l) if l.trim() == "cancel" => cancel.store(true, Ordering::SeqCst),
                        Ok(_) => {}
                        Err(_) => break,
                    }
                }
            });
        }
        let mut send = |e: &Event| {
            if let Ok(s) = serde_json::to_string(e) {
                let _ = writeln!(out, "{s}");
                let _ = out.flush();
            }
        };
        let result = write::run(&job, &cancel, &mut |e| send(&e));
        match result {
            Ok(s) => {
                send(&Event::Done(s));
                0
            }
            Err(f) => {
                send(&Event::Failed(f));
                1
            }
        }
    }
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::disks::Disk;

    #[test]
    fn job_round_trip() {
        let job = Job {
            image: "C:\\Users\\Alex\\Downloads\\zirah ü.raw".into(),
            disk: Disk {
                id: "2".into(),
                short_name: "Disk 2".into(),
                display_id: "Disk 2 · E:".into(),
                name: "USB DISK 3.0".into(),
                size: 32_000_000_000,
                bus: "USB".into(),
                volumes: vec![],
                fingerprint: "x|y".into(),
                test: false,
            },
            typed: "disk 2".into(),
            allow_large: false,
            verify: true,
        };
        let back = decode_job(&encode_job(&job)).unwrap();
        assert_eq!(back.disk, job.disk);
        assert_eq!(back.image, job.image);
        assert!(decode_job("zz").is_none());
    }
}
