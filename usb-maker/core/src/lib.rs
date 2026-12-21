//! Zirah USB Maker's engine.
//!
//! - [`disks`] lists the computer's USB sticks and other removable disks, and
//!   nothing else: never internal disks, never the disk the computer started from.
//! - [`image`] says what an image file is: its real size (also inside .zst and
//!   .xz), its partition table, whether it's a Zirah image or an ISO (and if
//!   so, whether it can start from a stick), whether it's complete, and whether
//!   a newer build sits next to it.
//! - [`parts`] finds the other parts of a split image, and checks the
//!   release's description and signed list beside it ([`signed`]).
//! - [`precheck`] reads an image through before anything is erased.
//! - [`write`] writes an image to a stick and reads it back to check every byte.
//! - `download` fetches a Zirah release, part by part, resumably.
//! - [`helper`] runs the write in a separate administrator process on Windows,
//!   so only that short-lived process is elevated.
//!
//! The safety rules are the same as `scripts/usb.sh` in the Zirah repository.

use serde::{Deserialize, Serialize};

pub mod disks;
#[cfg(feature = "download")]
pub mod download;
pub mod helper;
pub mod image;
pub mod parts;
mod platform;
pub mod precheck;
pub mod signed;
#[cfg(test)]
mod tests_release;
pub mod write;

/// Why a write didn't happen or didn't finish. `message` is plain words for
/// people; `detail` is the technical reason, shown smaller.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct Failure {
    pub code: FailCode,
    pub message: String,
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub detail: Option<String>,
    /// For a mismatch: where the first difference is, in bytes from the start.
    #[serde(default, skip_serializing_if = "Option::is_none")]
    pub offset: Option<u64>,
}

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub enum FailCode {
    /// What was read back differs from what was written.
    Mismatch,
    /// The stick is gone.
    Unplugged,
    /// A different stick (or different contents) is at the same place.
    Changed,
    /// The person didn't give permission (or it was refused).
    Permission,
    /// Something is using the stick, so it couldn't be unmounted.
    Busy,
    /// The image file changed while it was being written.
    ImageChanged,
    /// The image's partition table describes more than the file holds.
    ImageIncomplete,
    /// The image can't be read or isn't a disk image.
    ImageUnreadable,
    /// An ISO made only for DVDs: a PC can't start from a stick holding it.
    NotForUsb,
    /// A part of a split image isn't there.
    PartMissing,
    /// A part (or a downloaded file) isn't the one its description names.
    PartDamaged,
    /// A list of files beside the image, or a download's, doesn't carry
    /// Zirah's two signatures.
    NotSigned,
    /// A download couldn't be made (no connection, the server refused…).
    Download,
    /// Not enough free space for a download.
    NoRoom,
    TooSmall,
    TooLarge,
    /// The typed short name doesn't match the stick.
    NotConfirmed,
    Cancelled,
    Io,
}

impl Failure {
    pub fn new(code: FailCode, message: impl Into<String>) -> Self {
        Failure { code, message: message.into(), detail: None, offset: None }
    }

    pub fn detail(mut self, detail: impl Into<String>) -> Self {
        let d = detail.into();
        if !d.trim().is_empty() {
            self.detail = Some(d.trim().to_string());
        }
        self
    }

    pub fn io(context: &str, e: &std::io::Error) -> Self {
        let code = match e.kind() {
            std::io::ErrorKind::PermissionDenied => FailCode::Permission,
            std::io::ErrorKind::NotFound => FailCode::Unplugged,
            _ if is_gone(e) => FailCode::Unplugged,
            _ => FailCode::Io,
        };
        let message = match code {
            FailCode::Permission => "Permission to write to the stick wasn’t given.".to_string(),
            FailCode::Unplugged => "The stick was unplugged.".to_string(),
            _ => context.to_string(),
        };
        Failure::new(code, message).detail(format!("{context}: {e}"))
    }
}

impl std::fmt::Display for Failure {
    fn fmt(&self, f: &mut std::fmt::Formatter<'_>) -> std::fmt::Result {
        write!(f, "{}", self.message)?;
        if let Some(d) = &self.detail {
            write!(f, " ({d})")?;
        }
        Ok(())
    }
}

impl std::error::Error for Failure {}

/// Errors that mean the device went away mid-write.
fn is_gone(e: &std::io::Error) -> bool {
    match e.raw_os_error() {
        #[cfg(unix)]
        // Not EIO: a failing stick gives that too, and isn't "unplugged".
        Some(code) => code == libc::ENXIO || code == libc::ENODEV,
        // ERROR_DEVICE_NOT_CONNECTED, ERROR_NO_SUCH_DEVICE, ERROR_DEV_NOT_EXIST, ERROR_NOT_READY
        #[cfg(windows)]
        Some(code) => matches!(code, 1167 | 433 | 55 | 21),
        _ => false,
    }
}

/// Sizes the way people read them on sticks: decimal gigabytes.
pub fn human_size(bytes: u64) -> String {
    let gb = bytes as f64 / 1e9;
    if gb >= 1000.0 {
        format!("{:.1} TB", gb / 1000.0)
    } else if gb >= 10.0 {
        format!("{:.0} GB", gb)
    } else if gb >= 1.0 {
        format!("{:.1} GB", gb)
    } else {
        format!("{:.0} MB", bytes as f64 / 1e6)
    }
}
