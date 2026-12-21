//! macOS: `diskutil` lists and unmounts disks; `authopen` shows the system's
//! own administrator prompt and hands back a file descriptor for that one
//! disk, so nothing is installed and nothing keeps running as root.

use super::Opened;
use crate::disks::{Disk, Volume};
use crate::{FailCode, Failure};
use plist::{Dictionary, Value};
use std::collections::HashMap;
use std::fs::{File, OpenOptions};
use std::io::ErrorKind;
use std::os::fd::{AsRawFd, FromRawFd, OwnedFd, RawFd};
use std::os::unix::net::UnixStream;
use std::process::{Command, Stdio};

const DISKUTIL: &str = "/usr/sbin/diskutil";

fn diskutil_plist(args: &[&str]) -> Result<Value, String> {
    let out = Command::new(DISKUTIL).args(args).stdin(Stdio::null()).output().map_err(|e| e.to_string())?;
    if !out.status.success() {
        return Err(String::from_utf8_lossy(&out.stderr).trim().to_string());
    }
    Value::from_reader(std::io::Cursor::new(out.stdout)).map_err(|e| e.to_string())
}

fn s(d: &Dictionary, k: &str) -> String {
    d.get(k).and_then(|v| v.as_string()).unwrap_or("").trim().to_string()
}
fn b(d: &Dictionary, k: &str) -> Option<bool> {
    d.get(k).and_then(|v| v.as_boolean())
}
fn n(d: &Dictionary, k: &str) -> u64 {
    d.get(k).and_then(|v| v.as_unsigned_integer()).unwrap_or(0)
}

fn fs_name(content: &str, info: Option<&Dictionary>) -> String {
    if let Some(name) = info.map(|i| s(i, "FilesystemName")).filter(|x| !x.is_empty()) {
        return match name.as_str() {
            "MS-DOS (FAT32)" | "MS-DOS FAT32" => "FAT32".into(),
            "MS-DOS (FAT16)" | "MS-DOS FAT16" => "FAT16".into(),
            "ExFAT" => "exFAT".into(),
            "Windows_NTFS" | "NTFS" => "NTFS".into(),
            other => other.into(),
        };
    }
    match content {
        "DOS_FAT_32" => "FAT32",
        "DOS_FAT_16" | "DOS_FAT_12" => "FAT",
        "Windows_NTFS" => "NTFS",
        "EFI" | "C12A7328-F81F-11D2-BA4B-00A0C93EC93B" => "EFI",
        "Linux" | "Linux Filesystem" | "0FC63DAF-8483-4772-8E79-3D69D8477DE4" => "Linux",
        "Apple_APFS" => "APFS",
        "Apple_HFS" => "Mac OS Extended",
        "Microsoft Basic Data" => "Windows data",
        other => other,
    }
    .to_string()
}

pub fn list_removable() -> Result<Vec<Disk>, String> {
    // Disk images (hdiutil) only for testing, when asked for explicitly.
    let allow_images = std::env::var_os("ZIRAH_USB_ALLOW_DISK_IMAGES").is_some();
    let listing = if allow_images {
        diskutil_plist(&["list", "-plist", "external"])?
    } else {
        diskutil_plist(&["list", "-plist", "external", "physical"])?
    };
    let boot = diskutil_plist(&["info", "-plist", "/"])
        .ok()
        .and_then(|v| v.as_dictionary().map(|d| s(d, "ParentWholeDisk")))
        .unwrap_or_default();
    let dict = listing.as_dictionary().ok_or("unexpected diskutil output")?;
    let whole: Vec<String> = dict
        .get("WholeDisks")
        .and_then(|v| v.as_array())
        .map(|a| a.iter().filter_map(|x| x.as_string().map(String::from)).collect())
        .unwrap_or_default();
    let mut parts: HashMap<String, Vec<Dictionary>> = HashMap::new();
    for entry in dict.get("AllDisksAndPartitions").and_then(|v| v.as_array()).into_iter().flatten() {
        if let Some(d) = entry.as_dictionary() {
            let list = d.get("Partitions").and_then(|v| v.as_array()).cloned().unwrap_or_default();
            parts.insert(s(d, "DeviceIdentifier"), list.iter().filter_map(|p| p.as_dictionary().cloned()).collect());
        }
    }

    let mut out = Vec::new();
    for id in whole {
        if id == boot {
            continue;
        }
        let Ok(info) = diskutil_plist(&["info", "-plist", &format!("/dev/{id}")]) else { continue };
        let Some(d) = info.as_dictionary() else { continue };
        if b(d, "WholeDisk") != Some(true) || b(d, "Internal") == Some(true) {
            continue;
        }
        let image_backed = s(d, "BusProtocol") == "Disk Image";
        if s(d, "VirtualOrPhysical") == "Virtual" && !(allow_images && image_backed) {
            continue;
        }
        let size = n(d, "TotalSize").max(n(d, "Size"));
        if size == 0 {
            continue;
        }
        let mut name = s(d, "MediaName");
        if name.is_empty() {
            name = s(d, "IORegistryEntryName").trim_end_matches(" Media").to_string();
        }
        if name.is_empty() {
            name = "USB stick".into();
        }
        let bus = match s(d, "BusProtocol").as_str() {
            "USB" => "USB".to_string(),
            "Secure Digital" => "SD card".to_string(),
            "Disk Image" => "Disk image (test)".to_string(),
            "" => "External".to_string(),
            other => other.to_string(),
        };
        let mut volumes = Vec::new();
        let mut ids = Vec::new();
        for p in parts.get(&id).into_iter().flatten() {
            let pid = s(p, "DeviceIdentifier");
            let pinfo = diskutil_plist(&["info", "-plist", &format!("/dev/{pid}")]).ok();
            let pd = pinfo.as_ref().and_then(|v| v.as_dictionary());
            let mount = Some(s(p, "MountPoint")).filter(|m| !m.is_empty());
            let size = n(p, "Size");
            let used = match (pd, &mount) {
                (Some(pd), Some(_)) if n(pd, "Size") > 0 => Some(n(pd, "Size").saturating_sub(n(pd, "FreeSpace"))),
                _ => None,
            };
            ids.push(pd.map(|pd| format!("{}{}", s(pd, "DiskUUID"), s(pd, "VolumeUUID"))).unwrap_or_else(|| pid.clone()));
            volumes.push(Volume {
                device: pid,
                label: s(p, "VolumeName"),
                fs: fs_name(&s(p, "Content"), pd),
                size,
                used,
                mount,
            });
        }
        out.push(Disk {
            fingerprint: format!("{name}|{size}|{bus}|{}", ids.join(",")),
            short_name: id.clone(),
            display_id: id.clone(),
            id,
            name,
            size,
            bus,
            volumes,
            test: false,
        });
    }
    Ok(out)
}

pub fn open_disk(disk: &Disk) -> Result<Opened, Failure> {
    if !disk.id.starts_with("disk") || !disk.id[4..].chars().all(|c| c.is_ascii_digit()) {
        return Err(Failure::new(FailCode::Io, "That isn’t a whole disk.").detail(disk.id.clone()));
    }
    let raw = format!("/dev/r{}", disk.id);
    // Unmount first: macOS won't open a disk for writing while one of its
    // volumes is mounted ("Resource busy"), not even with an administrator's
    // password, which used to look like a refused password.
    let out = Command::new(DISKUTIL)
        .args(["unmountDisk", &format!("/dev/{}", disk.id)])
        .stdin(Stdio::null())
        .output()
        .map_err(|e| Failure::io("The stick couldn’t be unmounted", &e))?;
    if !out.status.success() {
        return Err(busy(disk).detail(String::from_utf8_lossy(&out.stderr).to_string()));
    }
    // An account that may open the disk already (root, or a disk image it
    // attached) needs no prompt; everyone else gets the system's own.
    let opened = match OpenOptions::new().read(true).write(true).open(&raw) {
        Ok(f) => Ok(f),
        Err(e) if e.kind() == ErrorKind::PermissionDenied => authopen(&raw, disk),
        Err(e) if e.raw_os_error() == Some(libc::EBUSY) => Err(busy(disk).detail(e.to_string())),
        Err(e) => Err(Failure::io("The stick couldn’t be opened", &e)),
    };
    match opened {
        Ok(file) => Ok(Opened { file, align: 4096, guard: None }),
        Err(f) => {
            // Nothing was written: put the stick's volumes back as they were.
            let _ = Command::new(DISKUTIL)
                .args(["mountDisk", &format!("/dev/{}", disk.id)])
                .stdin(Stdio::null())
                .stdout(Stdio::null())
                .stderr(Stdio::null())
                .status();
            Err(f)
        }
    }
}

fn busy(disk: &Disk) -> Failure {
    Failure::new(
        FailCode::Busy,
        format!("Something is using “{}”. Close any files or windows from it and try again. Nothing was written.", disk.name),
    )
}

pub fn finish_disk(disk: &Disk) {
    let _ = Command::new(DISKUTIL)
        .args(["eject", &format!("/dev/{}", disk.id)])
        .stdin(Stdio::null())
        .stdout(Stdio::null())
        .stderr(Stdio::null())
        .status();
}

/// Runs /usr/libexec/authopen, which asks for an administrator's password in
/// the system's own window, then passes the open disk back over a socket.
fn authopen(path: &str, disk: &Disk) -> Result<File, Failure> {
    let (ours, theirs) = UnixStream::pair().map_err(|e| Failure::io("Permission couldn’t be asked for", &e))?;
    let mut cmd = Command::new("/usr/libexec/authopen");
    cmd.arg("-stdoutpipe")
        .arg("-o")
        .arg(libc::O_RDWR.to_string())
        .arg(path)
        .stdin(Stdio::null())
        .stdout(Stdio::from(OwnedFd::from(theirs)))
        .stderr(Stdio::piped());
    let child = cmd.spawn().map_err(|e| Failure::io("Permission couldn’t be asked for", &e))?;
    // Our copy of the child's end must be closed, or a refusal never ends the wait.
    drop(cmd);
    let fd = recv_fd(ours.as_raw_fd());
    let out = child.wait_with_output();
    match fd {
        Some(fd) => Ok(unsafe { File::from_raw_fd(fd) }),
        None => {
            let why = out.map(|o| String::from_utf8_lossy(&o.stderr).to_string()).unwrap_or_default();
            // The password was right but the disk was in use.
            if why.contains("busy") {
                return Err(busy(disk).detail(why));
            }
            Err(Failure::new(FailCode::Permission, "Permission wasn’t given, so nothing was written.").detail(why))
        }
    }
}

/// Receives one file descriptor sent with SCM_RIGHTS.
fn recv_fd(sock: RawFd) -> Option<RawFd> {
    unsafe {
        let mut data = [0u8; 64];
        let mut iov = libc::iovec { iov_base: data.as_mut_ptr() as *mut libc::c_void, iov_len: data.len() };
        let space = libc::CMSG_SPACE(std::mem::size_of::<libc::c_int>() as u32) as usize;
        let mut control = vec![0u8; space];
        let mut msg: libc::msghdr = std::mem::zeroed();
        msg.msg_iov = &mut iov;
        msg.msg_iovlen = 1;
        msg.msg_control = control.as_mut_ptr() as *mut libc::c_void;
        msg.msg_controllen = space as _;
        loop {
            let r = libc::recvmsg(sock, &mut msg, 0);
            if r < 0 && std::io::Error::last_os_error().kind() == ErrorKind::Interrupted {
                continue;
            }
            if r <= 0 {
                return None;
            }
            break;
        }
        let c = libc::CMSG_FIRSTHDR(&msg);
        if c.is_null() || (*c).cmsg_level != libc::SOL_SOCKET || (*c).cmsg_type != libc::SCM_RIGHTS {
            return None;
        }
        Some(std::ptr::read_unaligned(libc::CMSG_DATA(c) as *const libc::c_int))
    }
}
