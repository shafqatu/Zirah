//! Linux: `lsblk` lists disks; udisks unmounts them and opens the disk after
//! polkit asks for permission (on Zirah, in Zirah's own password card).
//! Run as root, it unmounts and opens the disk directly.

use super::Opened;
use crate::disks::{Disk, Volume};
use crate::{FailCode, Failure};
use serde_json::Value;
use std::collections::HashMap;
use std::fs::OpenOptions;
use std::os::unix::fs::OpenOptionsExt;
use std::process::{Command, Stdio};

/// Mount points that mean "this disk runs the computer".
const SYSTEM_MOUNTS: &[&str] = &["/", "/boot", "/boot/efi", "/efi", "/usr", "/var", "/home", "[SWAP]"];

fn text(v: &Value, k: &str) -> String {
    match v.get(k) {
        Some(Value::String(s)) => s.trim().to_string(),
        Some(Value::Number(n)) => n.to_string(),
        _ => String::new(),
    }
}
fn num(v: &Value, k: &str) -> u64 {
    match v.get(k) {
        Some(Value::Number(n)) => n.as_u64().unwrap_or(0),
        Some(Value::String(s)) => s.trim().parse().unwrap_or(0),
        _ => 0,
    }
}
fn flag(v: &Value, k: &str) -> bool {
    match v.get(k) {
        Some(Value::Bool(b)) => *b,
        Some(Value::String(s)) => s == "1" || s == "true",
        Some(Value::Number(n)) => n.as_u64() == Some(1),
        _ => false,
    }
}
fn children(v: &Value) -> Vec<Value> {
    v.get("children").and_then(|c| c.as_array()).cloned().unwrap_or_default()
}
fn holds_system(v: &Value) -> bool {
    SYSTEM_MOUNTS.contains(&text(v, "mountpoint").as_str()) || children(v).iter().any(holds_system)
}

pub fn list_removable() -> Result<Vec<Disk>, String> {
    let allow_images = std::env::var_os("ZIRAH_USB_ALLOW_DISK_IMAGES").is_some();
    let out = Command::new("lsblk")
        .args(["-J", "-b", "-o", "NAME,KNAME,PATH,SIZE,RM,HOTPLUG,TRAN,TYPE,MODEL,VENDOR,SERIAL,RO,MOUNTPOINT,LABEL,FSTYPE,FSUSED,UUID"])
        .stdin(Stdio::null())
        .output()
        .map_err(|e| format!("lsblk: {e}"))?;
    if !out.status.success() {
        return Err(String::from_utf8_lossy(&out.stderr).trim().to_string());
    }
    let json: Value = serde_json::from_slice(&out.stdout).map_err(|e| e.to_string())?;
    let mut disks = Vec::new();
    for d in json.get("blockdevices").and_then(|b| b.as_array()).into_iter().flatten() {
        let kind = text(d, "type");
        let kname = text(d, "kname");
        let loop_test = allow_images && kind == "loop";
        if kind != "disk" && !loop_test {
            continue;
        }
        if flag(d, "ro") || kname.starts_with("zram") || kname.starts_with("sr") {
            continue;
        }
        let tran = text(d, "tran");
        let removable = flag(d, "rm") || flag(d, "hotplug") || tran == "usb" || tran == "mmc";
        if !removable && !loop_test {
            continue;
        }
        let size = num(d, "size");
        if size == 0 || holds_system(d) {
            continue;
        }
        let mut name = format!("{} {}", text(d, "vendor"), text(d, "model")).trim().replace('_', " ");
        if name.is_empty() {
            name = if loop_test { format!("Loop device {kname}") } else { "USB stick".into() };
        }
        let bus = match tran.as_str() {
            "usb" => "USB".to_string(),
            "mmc" => "SD card".to_string(),
            "" if loop_test => "Loop device (test)".to_string(),
            "" => "Removable".to_string(),
            other => other.to_uppercase(),
        };
        let kids = children(d);
        let volumes: Vec<Volume> = kids
            .iter()
            .map(|p| Volume {
                device: text(p, "kname"),
                label: text(p, "label"),
                fs: match text(p, "fstype").as_str() {
                    "vfat" => "FAT32".to_string(),
                    "exfat" => "exFAT".to_string(),
                    "ntfs" | "ntfs3" => "NTFS".to_string(),
                    other => other.to_string(),
                },
                size: num(p, "size"),
                used: Some(num(p, "fsused")).filter(|&u| u > 0),
                mount: Some(text(p, "mountpoint")).filter(|m| !m.is_empty()),
            })
            .collect();
        let ids: Vec<String> = kids.iter().map(|p| text(p, "uuid")).collect();
        disks.push(Disk {
            fingerprint: format!("{name}|{}|{size}|{}", text(d, "serial"), ids.join(",")),
            id: kname.clone(),
            short_name: kname.clone(),
            display_id: format!("/dev/{kname}"),
            name,
            size,
            bus,
            volumes,
            test: false,
        });
    }
    Ok(disks)
}

fn valid_kname(k: &str) -> bool {
    !k.is_empty() && k.chars().all(|c| c.is_ascii_alphanumeric())
}

pub fn open_disk(disk: &Disk) -> Result<Opened, Failure> {
    if !valid_kname(&disk.id) {
        return Err(Failure::new(FailCode::Io, "That isn’t a disk name.").detail(disk.id.clone()));
    }
    let path = format!("/dev/{}", disk.id);
    let busy = |why: String| {
        Failure::new(
            FailCode::Busy,
            format!("Something is using “{}”. Close any files or windows from it and try again. Nothing was written.", disk.name),
        )
        .detail(why)
    };

    if unsafe { libc::geteuid() } == 0 {
        for v in disk.volumes.iter().filter(|v| v.mount.is_some()) {
            let out = Command::new("umount").arg(format!("/dev/{}", v.device)).output().map_err(|e| busy(e.to_string()))?;
            if !out.status.success() {
                return Err(busy(String::from_utf8_lossy(&out.stderr).to_string()));
            }
        }
        let file = OpenOptions::new()
            .read(true)
            .write(true)
            .custom_flags(libc::O_EXCL | libc::O_DIRECT | libc::O_CLOEXEC)
            .open(&path)
            .map_err(|e| if e.raw_os_error() == Some(libc::EBUSY) { busy(e.to_string()) } else { Failure::io("The stick couldn’t be opened", &e) })?;
        return Ok(Opened { file, align: 4096, guard: None });
    }

    let conn = zbus::blocking::Connection::system().map_err(|e| {
        Failure::new(FailCode::Permission, "Zirah USB Maker needs udisks to write sticks, or to be run as an administrator (sudo).").detail(e.to_string())
    })?;
    let obj = |k: &str| format!("/org/freedesktop/UDisks2/block_devices/{k}");
    for v in disk.volumes.iter().filter(|v| v.mount.is_some() && valid_kname(&v.device)) {
        let fs = zbus::blocking::Proxy::new(&conn, "org.freedesktop.UDisks2", obj(&v.device), "org.freedesktop.UDisks2.Filesystem")
            .map_err(|e| udisks_failure(e, disk))?;
        let no_opts: HashMap<&str, zbus::zvariant::Value> = HashMap::new();
        let r: Result<(), zbus::Error> = fs.call("Unmount", &(no_opts,));
        if let Err(e) = r {
            return Err(udisks_failure(e, disk));
        }
    }
    let block = zbus::blocking::Proxy::new(&conn, "org.freedesktop.UDisks2", obj(&disk.id), "org.freedesktop.UDisks2.Block")
        .map_err(|e| udisks_failure(e, disk))?;
    let mut opts: HashMap<&str, zbus::zvariant::Value> = HashMap::new();
    opts.insert("flags", zbus::zvariant::Value::from(libc::O_EXCL | libc::O_DIRECT));
    let fd: zbus::zvariant::OwnedFd = block.call("OpenDevice", &("rw", opts)).map_err(|e| udisks_failure(e, disk))?;
    let fd: std::os::fd::OwnedFd = fd.into();
    Ok(Opened { file: std::fs::File::from(fd), align: 4096, guard: None })
}

fn udisks_failure(e: zbus::Error, disk: &Disk) -> Failure {
    let text = e.to_string();
    if text.contains("NotAuthorized") {
        Failure::new(FailCode::Permission, "Permission wasn’t given, so nothing was written.").detail(text)
    } else if text.contains("DeviceBusy") || text.contains("target is busy") {
        Failure::new(
            FailCode::Busy,
            format!("Something is using “{}”. Close any files or windows from it and try again. Nothing was written.", disk.name),
        )
        .detail(text)
    } else {
        Failure::new(FailCode::Io, "The stick couldn’t be opened.").detail(text)
    }
}

pub fn finish_disk(_disk: &Disk) {
    unsafe { libc::sync() };
}
