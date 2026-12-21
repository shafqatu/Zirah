//! The disks a Zirah image may be written to: USB sticks and other
//! removable disks only.

use crate::{platform, FailCode, Failure};
use serde::{Deserialize, Serialize};

/// Disks bigger than this are greyed out unless the person allows them, as
/// `scripts/usb.sh` refuses them without ZIRAH_USB_ALLOW_LARGE=1: they're
/// usually backup drives, not USB sticks.
pub const LARGE_DISK: u64 = 300_000_000_000;

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct Disk {
    /// What the platform opens: "disk4" (macOS), "2" (Windows PhysicalDrive2),
    /// "sdb" (Linux), or a file path for a test target.
    pub id: String,
    /// What the person types to confirm: "disk4", "Disk 2", "sdb".
    pub short_name: String,
    /// How the system names it: "disk4", "Disk 2 · E:", "/dev/sdb".
    pub display_id: String,
    /// The stick's own name ("SanDisk Ultra"), or a plain fallback.
    pub name: String,
    pub size: u64,
    /// "USB", "SD card", ...
    pub bus: String,
    /// What's on it now.
    pub volumes: Vec<Volume>,
    /// Name, size, serial and partition IDs: if any of these change between
    /// confirming and writing, the stick was swapped and the write stops.
    pub fingerprint: String,
    /// A file standing in for a stick (ZIRAH_USB_TEST_TARGET), for testing.
    #[serde(default)]
    pub test: bool,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct Volume {
    /// The platform's name for the partition or volume ("disk4s1", "sdb1",
    /// or a Windows volume GUID path).
    pub device: String,
    pub label: String,
    /// "FAT32", "exFAT", "NTFS", "ext4", ...
    pub fs: String,
    pub size: u64,
    /// Bytes in use, when the volume is mounted.
    pub used: Option<u64>,
    /// Where it's mounted ("/Volumes/BACKUP", "E:\", "/media/alex/BACKUP").
    pub mount: Option<String>,
}

/// Every disk that may be written to, plus the test target if one is set.
pub fn list() -> Result<Vec<Disk>, Failure> {
    let mut disks = platform::list_removable().map_err(|e| Failure::new(FailCode::Io, "The USB sticks couldn’t be listed.").detail(e))?;
    if let Some(t) = test_target() {
        disks.push(t);
    }
    Ok(disks)
}

/// ZIRAH_USB_TEST_TARGET=/path/to/file.img makes that file appear as a
/// "stick", so the whole flow can be tried without a real one. The file must
/// exist; its size is the stick's size.
pub fn test_target() -> Option<Disk> {
    let path = std::env::var_os("ZIRAH_USB_TEST_TARGET")?;
    let path = std::path::PathBuf::from(path);
    let meta = std::fs::metadata(&path).ok()?;
    if !meta.is_file() {
        return None;
    }
    let name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    Some(Disk {
        id: path.display().to_string(),
        short_name: "test".into(),
        display_id: "test file".into(),
        name: format!("Test target {name}"),
        size: meta.len(),
        bus: "File".into(),
        volumes: vec![],
        fingerprint: format!("file:{}:{}", path.display(), meta.len()),
        test: true,
    })
}

/// The same disk, looked up again just before writing. Fails if it's gone or
/// isn't the same stick any more.
pub fn recheck(disk: &Disk) -> Result<Disk, Failure> {
    let now = list()?;
    match now.into_iter().find(|d| d.id == disk.id) {
        None => Err(Failure::new(FailCode::Unplugged, format!("“{}” isn’t plugged in any more. Nothing was written.", disk.name))),
        Some(d) if d.fingerprint != disk.fingerprint => Err(Failure::new(
            FailCode::Changed,
            format!("A different stick, or different contents, is now at {}. Nothing was written; choose the stick again.", disk.display_id),
        )
        .detail(format!("expected {} found {}", disk.fingerprint, d.fingerprint))),
        Some(d) => Ok(d),
    }
}

/// Whether what the person typed is the stick's short name. Case, spaces and
/// a leading /dev/ don't matter.
pub fn confirm_matches(typed: &str, short_name: &str) -> bool {
    let norm = |s: &str| {
        let s = s.trim().to_lowercase();
        let s = s.strip_prefix("/dev/").unwrap_or(&s).to_string();
        s.chars().filter(|c| !c.is_whitespace()).collect::<String>()
    };
    let t = norm(typed);
    !t.is_empty() && t == norm(short_name)
}

#[cfg(test)]
mod tests {
    use super::*;

    #[test]
    fn confirmation() {
        assert!(confirm_matches("disk4", "disk4"));
        assert!(confirm_matches(" Disk 2 ", "Disk 2"));
        assert!(confirm_matches("disk2", "Disk 2"));
        assert!(confirm_matches("/dev/sdb", "sdb"));
        assert!(!confirm_matches("disk5", "disk4"));
        assert!(!confirm_matches("", "disk4"));
        assert!(!confirm_matches("disk", "disk4"));
    }
}
