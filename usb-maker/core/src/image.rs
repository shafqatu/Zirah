//! What an image file is, before anything is written.

use crate::parts::{self, Joined, Listed, PartFile};
use crate::signed::Keys;
use crate::{FailCode, Failure};
use serde::{Deserialize, Serialize};
use std::fs::File;
use std::io::{self, BufReader, Read, Seek, SeekFrom};
use std::path::{Path, PathBuf};
use std::time::UNIX_EPOCH;

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "lowercase")]
pub enum Compression {
    None,
    Zstd,
    Xz,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct ImageInfo {
    pub path: String,
    pub file_name: String,
    pub compression: Compression,
    /// Bytes in the file itself.
    pub file_size: u64,
    /// Bytes that go on the stick (the unpacked size for .zst and .xz).
    pub size: u64,
    /// When the file was last changed, in seconds since 1970 (its build time).
    pub built: u64,
    pub gpt: Option<Gpt>,
    /// A GPT disk with an EFI system partition and a root or /usr partition
    /// for a known architecture, like every Zirah image. A Zirah .iso is one
    /// too (and also has `iso`): it's Zirah first.
    pub zirah: bool,
    /// "x86_64" or "arm64", from the root partition's type.
    pub arch: Option<String>,
    /// An ISO 9660 image (a CD/DVD image), as other systems' installers ship,
    /// and as Zirah's own .iso is made (with Zirah's GPT in it).
    pub iso: Option<Iso>,
    /// The partition table (or, in an ISO, its own size) describes more than
    /// the file holds: the image was cut short, or is still being built.
    pub incomplete: bool,
    /// A newer build of the same machine type next to this image (Zirah's
    /// out/<arch>-hardware vs out/<arch>), as `scripts/usb.sh` warns.
    pub newer_build: Option<NewerBuild>,
    /// A .zst split into numbered parts: all of them, in order (`path` is
    /// the first). Empty for an image in one file.
    #[serde(default)]
    pub parts: Vec<PartFile>,
    /// The release's description of the image, found beside it and checked
    /// against the files (and against Zirah's signatures, when its signed
    /// list is there too).
    #[serde(default)]
    pub listed: Option<Listed>,
    /// How the image is read through before anything is erased.
    #[serde(default)]
    pub precheck: Precheck,
    /// The least a stick must hold for this image to start from it: the
    /// image itself, and for a sealed Zirah also the data partition its first
    /// start makes beside it ([`stick_need`]).
    #[serde(default)]
    pub stick_need: u64,
}

/// The check before anything is erased ([`crate::precheck`]).
#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq, Default)]
#[serde(rename_all = "lowercase")]
pub enum Precheck {
    /// Nothing more to check (a raw image's size is checked from its tables).
    #[default]
    None,
    /// Each file's SHA-256 against its description: a few seconds.
    Hashes,
    /// Unpacked once, to the end: zstd's own checksum and the size in its
    /// header. Catches a last part that's missing, or a download cut short.
    Unpack,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Iso {
    /// Its volume name, such as "Debian 13.2.0 amd64 n".
    pub label: String,
    /// The bytes the ISO says it holds (volume space × block size).
    pub volume_bytes: u64,
    /// It carries a partition table of its own (MBR or GPT) next to the ISO
    /// one, a "hybrid" ISO, so a PC can start from a stick holding a copy of
    /// it. ISOs made only for DVDs (Windows install discs, for one) have none.
    pub usb_ready: bool,
    /// Its partition table has an EFI system partition: it starts on UEFI PCs,
    /// not only the older BIOS way.
    pub uefi: bool,
}

impl ImageInfo {
    /// The bytes the image's own tables say it holds: the ISO's size, else the
    /// disk its GPT was made for. A Zirah .iso holds both, so the larger.
    pub fn described_bytes(&self) -> u64 {
        described(self.iso.as_ref(), self.gpt.as_ref(), self.zirah)
    }
}

fn described(iso: Option<&Iso>, gpt: Option<&Gpt>, zirah: bool) -> u64 {
    match (iso, gpt) {
        // Zirah's GPT ends inside its .iso, so both must fit in the file.
        (Some(i), Some(g)) if zirah => i.volume_bytes.max(g.disk_bytes),
        // Another system's GPT can be odd (ISO blocks are 2048 bytes); its
        // ISO size is the one to trust.
        (Some(i), _) => i.volume_bytes,
        (None, Some(g)) => g.disk_bytes,
        _ => 0,
    }
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Gpt {
    pub sector_size: u32,
    /// The disk size the partition table was made for.
    pub disk_bytes: u64,
    pub partitions: Vec<Partition>,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Partition {
    pub type_guid: String,
    pub name: String,
    pub first_lba: u64,
    pub last_lba: u64,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct NewerBuild {
    pub path: String,
    pub built: u64,
}

/// The least room a sealed Zirah's first start needs for its data partition
/// (/, /var, /home), beside the image's own partitions: the stick's
/// `SizeMinBytes=` in mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/repart.d/
/// 50-root.conf, which a test below checks this against. (The second system
/// copy is made only where there's room for it too, so it isn't counted.)
pub const ZIRAH_DATA_MIN: u64 = 1 << 30;

/// The room a sealed Zirah's system (/usr, slot A) gets on a stick, so later
/// versions fit in it: the stick's `SizeMaxBytes=` in .../repart.d/
/// 20-usr-a.conf, which a test below checks this against. A Zirah .iso
/// carries /usr at its real size, as its last partition, and the stick's
/// first start grows that partition to this.
pub const ZIRAH_USR_SLOT: u64 = 4 << 30;

const ESP: &str = "C12A7328-F81F-11D2-BA4B-00A0C93EC93B";
/// Discoverable Partitions Specification: /usr per architecture (a sealed
/// Zirah's system, labelled zirah_<version>).
const USR_TYPES: &[&str] = &["8484680C-9521-48C6-9C11-B0720656F69E", "B0E01050-EE5F-4390-949A-9101B17104E9"];

/// A sealed Zirah's /usr partition (labelled zirah_<version>), if any.
fn sealed_usr(g: &Gpt) -> Option<&Partition> {
    g.partitions.iter().find(|p| USR_TYPES.contains(&p.type_guid.as_str()) && p.name.starts_with("zirah_"))
}

/// Where the image's partitions end, in bytes.
fn partitions_end(g: &Gpt) -> u64 {
    g.partitions.iter().map(|p| (p.last_lba + 1) * g.sector_size as u64).max().unwrap_or(0)
}

/// Where a sealed Zirah's system ends on the stick once its first start has
/// grown it: when /usr is the last partition, at least [`ZIRAH_USR_SLOT`]
/// from its start. None for any other image, or a /usr that isn't last.
fn grown_usr_end(g: &Gpt) -> Option<u64> {
    let usr = sealed_usr(g)?;
    let last = g.partitions.iter().max_by_key(|p| p.last_lba)?;
    (last.first_lba == usr.first_lba).then(|| usr.first_lba * g.sector_size as u64 + ZIRAH_USR_SLOT)
}

/// Whether the stick's first start grows this image's system: a sealed
/// Zirah whose /usr is last and smaller than [`ZIRAH_USR_SLOT`] (a Zirah
/// .iso), so the stick needs that room too.
pub fn usr_grows(gpt: Option<&Gpt>) -> bool {
    gpt.and_then(|g| grown_usr_end(g).map(|end| end > partitions_end(g))).unwrap_or(false)
}

/// The bytes a stick needs for this image to start from it. Any image needs
/// its own size. A sealed Zirah (a /usr partition labelled zirah_<version>)
/// makes its data partition at its first start, after its last partition:
/// from where that ends (rounded up to 4 KiB, as systemd-repart puts it),
/// [`ZIRAH_DATA_MIN`], and 1 MiB for the partition table's copy at the end
/// and rounding. When /usr is the last partition (as in a Zirah .iso, which
/// carries it at its real size), it ends no sooner than its start +
/// [`ZIRAH_USR_SLOT`], as the first start grows it to that. Taken from the
/// image's own partition table, so a Zirah whose partitions grow needs more
/// by itself.
pub fn stick_need(gpt: Option<&Gpt>, size: u64) -> u64 {
    let Some(g) = gpt else { return size };
    if sealed_usr(g).is_none() {
        return size;
    }
    let end = partitions_end(g).max(grown_usr_end(g).unwrap_or(0));
    (end.div_ceil(4096) * 4096 + ZIRAH_DATA_MIN + (1 << 20)).max(size)
}

/// Discoverable Partitions Specification: root and /usr per architecture.
const ARCH_TYPES: &[(&str, &str)] = &[
    ("4F68BCE3-E8CD-4DB1-96E7-FBCAF984B709", "x86_64"), // root x86-64
    ("8484680C-9521-48C6-9C11-B0720656F69E", "x86_64"), // usr x86-64
    ("B921B045-1DF0-41C3-AF44-4C6F280D3FAE", "arm64"),  // root arm64
    ("B0E01050-EE5F-4390-949A-9101B17104E9", "arm64"),  // usr arm64
];

fn unreadable(path: &Path, why: impl Into<String>) -> Failure {
    Failure::new(FailCode::ImageUnreadable, "This file can’t be used as an image.")
        .detail(format!("{}: {}", path.display(), why.into()))
}

/// The largest zstd window accepted: 2^27 bytes (zstd's own default limit;
/// Zirah packs with `--long=27`), so unpacking never needs more memory.
pub const ZSTD_WINDOW_LOG_MAX: u32 = 27;

/// Looks at an image without changing it, checking any signed list beside
/// it with Zirah's release keys.
pub fn inspect(path: &Path) -> Result<ImageInfo, Failure> {
    inspect_with(path, &Keys::release())
}

/// [`inspect`], with the keys a signed list beside the image must carry.
pub fn inspect_with(path: &Path, keys: &Keys) -> Result<ImageInfo, Failure> {
    // From the full path: the parts and the description are found beside it,
    // and the check before erasing knows the image by it.
    // (absolute, not canonical: no \\?\ paths on Windows, links kept)
    let full = std::path::absolute(path).ok();
    let path = full.as_deref().unwrap_or(path);
    let set = parts::find(path)?;
    let chosen: Vec<PathBuf> = set.clone().unwrap_or_else(|| vec![path.to_path_buf()]);
    let path = chosen[0].as_path();
    let meta = std::fs::metadata(path).map_err(|e| unreadable(path, e.to_string()))?;
    if !meta.is_file() {
        return Err(unreadable(path, "not a regular file"));
    }
    let mut part_files = vec![];
    if set.is_some() {
        for p in &chosen {
            let size = std::fs::metadata(p).map_err(|e| unreadable(p, e.to_string()))?.len();
            part_files.push(PartFile { path: p.display().to_string(), name: p.file_name().unwrap().to_string_lossy().into_owned(), size });
        }
    }
    let file_size = if set.is_some() { part_files.iter().map(|p| p.size).sum() } else { meta.len() };
    if file_size == 0 {
        return Err(unreadable(path, "the file is empty"));
    }
    let built = meta
        .modified()
        .ok()
        .and_then(|t| t.duration_since(UNIX_EPOCH).ok())
        .map(|d| d.as_secs())
        .unwrap_or(0);

    let mut f = File::open(path).map_err(|e| unreadable(path, e.to_string()))?;
    let mut magic = [0u8; 6];
    let got = read_full(&mut f, &mut magic).map_err(|e| unreadable(path, e.to_string()))?;
    let compression = if got >= 4 && magic[..4] == [0x28, 0xB5, 0x2F, 0xFD] {
        Compression::Zstd
    } else if got == 6 && magic == [0xFD, b'7', b'z', b'X', b'Z', 0x00] {
        Compression::Xz
    } else {
        Compression::None
    };

    if set.is_some() && compression != Compression::Zstd {
        return Err(unreadable(path, "numbered parts must be a .zst split into pieces, and this one doesn’t start like zstd"));
    }
    let size = match compression {
        Compression::None => file_size,
        Compression::Zstd => {
            let (size, window_log) = zstd_header(&mut f).map_err(|e| unreadable(path, e))?;
            if window_log > ZSTD_WINDOW_LOG_MAX {
                return Err(unreadable(path, format!(
                    "it was packed with a {} MiB window (zstd --long={window_log}); USB Maker unpacks windows up to {} MiB (--long={ZSTD_WINDOW_LOG_MAX}), as Zirah packs them",
                    (1u64 << window_log) >> 20,
                    (1u64 << ZSTD_WINDOW_LOG_MAX) >> 20
                )));
            }
            size
        }
        Compression::Xz => xz_uncompressed_size(&mut f).map_err(|e| unreadable(path, e))?,
    };
    if size == 0 {
        return Err(unreadable(path, "the image is empty"));
    }
    let listed = parts::listing(&chosen, keys)?;
    if let Some(l) = listed.as_ref().filter(|l| l.raw_size != size) {
        return Err(unreadable(path, format!("its header says it unpacks to {size} bytes, its description says {}", l.raw_size)));
    }

    // The first 64 KiB hold the protective MBR and the GPT, for 512 and 4096
    // byte sectors alike.
    let mut head = vec![0u8; 64 * 1024];
    let mut reader = open_files(&chosen, compression).map_err(|e| unreadable(path, e.to_string()))?;
    let n = read_full(&mut reader, &mut head).map_err(|e| unreadable(path, e.to_string()))?;
    head.truncate(n);
    let gpt = parse_gpt(&head);
    let iso = parse_iso(&head, gpt.as_ref());
    if let Some(i) = &iso {
        if !i.usb_ready {
            return Err(Failure::new(FailCode::NotForUsb, "This ISO can’t start a computer from a USB stick")
                .detail("It was made for DVDs: it has no partition table of its own, so a PC won’t start from a stick holding a copy of it. Windows install discs are like this; they need a tool that copies their files onto the stick instead."));
        }
    }

    let arch = gpt.as_ref().and_then(|g| {
        g.partitions.iter().find_map(|p| ARCH_TYPES.iter().find(|(t, _)| *t == p.type_guid).map(|(_, a)| a.to_string()))
    });
    let has_esp = gpt.as_ref().map(|g| g.partitions.iter().any(|p| p.type_guid == ESP)).unwrap_or(false);
    let zirah = has_esp && arch.is_some();
    let incomplete = described(iso.as_ref(), gpt.as_ref(), zirah) > size;
    // An ISO knows when it was made; the file's date is only when it was saved.
    let built = iso_created(&head).unwrap_or(built);
    // A release's description says when it was built, and how big it is unpacked.
    let built = listed.as_ref().map(|l| l.built).unwrap_or(built);
    let precheck = match (&listed, compression) {
        (Some(_), _) => Precheck::Hashes,
        (None, Compression::Zstd) => Precheck::Unpack,
        _ => Precheck::None,
    };
    let file_name = path.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    // A split image goes by the name of the .zst it was split from.
    let file_name = match parts::part_number(&file_name) {
        Some((base, _)) if set.is_some() => base.to_string(),
        _ => file_name,
    };

    let stick_need = stick_need(gpt.as_ref(), size);
    Ok(ImageInfo {
        path: path.display().to_string(),
        file_name,
        compression,
        file_size,
        size,
        built,
        zirah,
        arch,
        incomplete,
        iso,
        gpt,
        newer_build: newer_build(path, built),
        parts: part_files,
        listed,
        precheck,
        stick_need,
    })
}

/// The image's files: its parts in order, or the one file.
pub fn files(info: &ImageInfo) -> Vec<PathBuf> {
    if info.parts.is_empty() {
        vec![PathBuf::from(&info.path)]
    } else {
        info.parts.iter().map(|p| PathBuf::from(&p.path)).collect()
    }
}

/// A reader of the bytes that go on the stick (unpacked for .zst and .xz,
/// and the parts joined, for a split image).
pub fn open_reader(info: &ImageInfo) -> io::Result<Box<dyn Read + Send>> {
    open_files(&files(info), info.compression)
}

fn open_files(files: &[PathBuf], compression: Compression) -> io::Result<Box<dyn Read + Send>> {
    let f: Box<dyn Read + Send> = if files.len() == 1 { Box::new(File::open(&files[0])?) } else { Box::new(Joined::new(files.to_vec())) };
    match compression {
        Compression::None => Ok(Box::new(BufReader::with_capacity(1 << 20, f))),
        #[cfg(feature = "compressed")]
        Compression::Zstd => {
            let mut d = zstd::stream::read::Decoder::new(f)?;
            d.window_log_max(ZSTD_WINDOW_LOG_MAX)?;
            Ok(Box::new(d))
        }
        #[cfg(feature = "compressed")]
        Compression::Xz => Ok(Box::new(liblzma::read::XzDecoder::new_multi_decoder(BufReader::with_capacity(1 << 20, f)))),
        #[cfg(not(feature = "compressed"))]
        _ => Err(io::Error::new(io::ErrorKind::Unsupported, "this build can’t unpack compressed images")),
    }
}

/// Reads until `buf` is full or the end; returns how much was read.
pub(crate) fn read_full(r: &mut dyn Read, buf: &mut [u8]) -> io::Result<usize> {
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

fn guid(b: &[u8]) -> String {
    format!(
        "{:08X}-{:04X}-{:04X}-{:02X}{:02X}-{:02X}{:02X}{:02X}{:02X}{:02X}{:02X}",
        u32::from_le_bytes([b[0], b[1], b[2], b[3]]),
        u16::from_le_bytes([b[4], b[5]]),
        u16::from_le_bytes([b[6], b[7]]),
        b[8], b[9], b[10], b[11], b[12], b[13], b[14], b[15]
    )
}

fn le64(b: &[u8], at: usize) -> u64 {
    u64::from_le_bytes(b[at..at + 8].try_into().unwrap())
}

fn le32(b: &[u8], at: usize) -> u32 {
    u32::from_le_bytes(b[at..at + 4].try_into().unwrap())
}

/// Parses a GPT from the start of a disk image (512- or 4096-byte sectors).
pub fn parse_gpt(head: &[u8]) -> Option<Gpt> {
    for sector in [512usize, 4096] {
        if head.len() < sector + 92 || &head[sector..sector + 8] != b"EFI PART" {
            continue;
        }
        let h = &head[sector..];
        let alternate_lba = le64(h, 32);
        let entries_lba = le64(h, 72) as usize;
        let count = le32(h, 80) as usize;
        let entry_size = le32(h, 84) as usize;
        if entry_size < 128 || count > 1024 {
            return None;
        }
        let mut partitions = Vec::new();
        for i in 0..count {
            let at = entries_lba * sector + i * entry_size;
            if at + 128 > head.len() {
                break;
            }
            let e = &head[at..at + 128];
            if e[..16].iter().all(|&x| x == 0) {
                continue;
            }
            let name: Vec<u16> = e[56..128].chunks(2).map(|c| u16::from_le_bytes([c[0], c[1]])).take_while(|&c| c != 0).collect();
            partitions.push(Partition {
                type_guid: guid(&e[..16]),
                name: String::from_utf16_lossy(&name),
                first_lba: le64(e, 32),
                last_lba: le64(e, 40),
            });
        }
        let my_lba = le64(h, 24);
        let last_lba = alternate_lba.max(my_lba).max(partitions.iter().map(|p| p.last_lba).max().unwrap_or(0));
        return Some(Gpt { sector_size: sector as u32, disk_bytes: (last_lba + 1) * sector as u64, partitions });
    }
    None
}

/// The first 64 KiB hold the ISO 9660 volume descriptors too: 2048-byte
/// sectors from 16 on, the primary one (type 1) first, a terminator (255) last.
fn iso_descriptor(head: &[u8]) -> Option<&[u8]> {
    (16..32).map_while(|n| head.get(n * 2048..(n + 1) * 2048)).take_while(|d| d[0] != 255).find(|d| d[0] == 1 && &d[1..6] == b"CD001")
}

/// A UDF disc (DVD and Blu-ray images with no ISO 9660 part): its volume
/// recognition sequence, from sector 16 on.
fn is_udf(head: &[u8]) -> bool {
    (16..32).map_while(|n| head.get(n * 2048 + 1..n * 2048 + 6)).any(|id| id == b"BEA01" || id == b"NSR02" || id == b"NSR03")
}

/// What an ISO is, from its primary volume descriptor and the partition
/// tables in the 32 KiB before it (empty on a DVD-only ISO).
pub fn parse_iso(head: &[u8], gpt: Option<&Gpt>) -> Option<Iso> {
    let (label, volume_bytes) = match iso_descriptor(head) {
        Some(d) => {
            let label = String::from_utf8_lossy(&d[40..72]).trim_end_matches([' ', '\0']).to_string();
            let block = match u16::from_le_bytes([d[128], d[129]]) as u64 {
                0 => 2048,
                b => b,
            };
            (label, le32(d, 80) as u64 * block)
        }
        // Its size is in its own tables, deeper in; 0: not checked.
        None if is_udf(head) => (String::new(), 0),
        None => return None,
    };
    let mbr = mbr_types(head);
    let usb_ready = gpt.is_some() || !mbr.is_empty();
    // 0xEF: an EFI partition in the MBR (Debian, Arch). 0xEE: a GPT disk (Ubuntu,
    // Fedora), which is for UEFI even when its table lies past the part read here.
    let uefi = gpt.map(|g| g.partitions.iter().any(|p| p.type_guid == ESP)).unwrap_or(false) || mbr.iter().any(|&t| t == 0xEF || t == 0xEE);
    Some(Iso { label, volume_bytes, usb_ready, uefi })
}

/// The types of the MBR's partitions that hold any sectors (none if there's no MBR).
fn mbr_types(head: &[u8]) -> Vec<u8> {
    if head.len() < 512 || head[510] != 0x55 || head[511] != 0xAA {
        return Vec::new();
    }
    (0..4).map(|i| &head[446 + i * 16..462 + i * 16]).filter(|e| le32(e, 12) > 0).map(|e| e[4]).collect()
}

/// When an ISO was made, from its volume descriptor ("YYYYMMDDHHMMSScc" and
/// the time zone in 15-minute steps), in seconds since 1970.
fn iso_created(head: &[u8]) -> Option<u64> {
    let b = &iso_descriptor(head)?[813..830];
    let s = std::str::from_utf8(&b[..14]).ok()?;
    if !s.bytes().all(|c| c.is_ascii_digit()) {
        return None;
    }
    let n = |at: usize, len: usize| s[at..at + len].parse::<i64>().unwrap_or(0);
    let (y, mo, d) = (n(0, 4), n(4, 2), n(6, 2));
    if y < 1980 || !(1..=12).contains(&mo) || !(1..=31).contains(&d) {
        return None;
    }
    // Days since 1970 for a date in the proleptic Gregorian calendar (Howard Hinnant's days_from_civil).
    let yy = if mo <= 2 { y - 1 } else { y };
    let era = yy.div_euclid(400);
    let yoe = yy - era * 400;
    let doy = (153 * (if mo > 2 { mo - 3 } else { mo + 9 }) + 2) / 5 + d - 1;
    let days = era * 146_097 + yoe * 365 + yoe / 4 - yoe / 100 + doy - 719_468;
    let zone = b[16] as i8 as i64 * 15 * 60;
    let t = days * 86_400 + n(8, 2) * 3600 + n(10, 2) * 60 + n(12, 2) - zone;
    (t > 0).then_some(t as u64)
}

/// The unpacked size and the window (as a power of two) from a zstd frame header.
fn zstd_header(f: &mut File) -> Result<(u64, u32), String> {
    let mut h = [0u8; 18];
    f.seek(SeekFrom::Start(0)).map_err(|e| e.to_string())?;
    let n = read_full(f, &mut h).map_err(|e| e.to_string())?;
    if n < 6 {
        return Err("the zstd file is too short".into());
    }
    let fhd = h[4];
    let fcs_flag = fhd >> 6;
    let single = (fhd >> 5) & 1 == 1;
    let did_flag = fhd & 3;
    // The window descriptor: an exponent and an eighths mantissa, rounded up.
    let window_log = if single { 0 } else { 10 + (h[5] >> 3) as u32 + u32::from(h[5] & 7 != 0) };
    let at = 5 + if single { 0 } else { 1 } + [0, 1, 2, 4][did_flag as usize];
    let fcs_len = match (fcs_flag, single) {
        (0, true) => 1,
        (0, false) => 0,
        (1, _) => 2,
        (2, _) => 4,
        _ => 8,
    };
    if fcs_len == 0 || at + fcs_len > n {
        return Err("the zstd file doesn’t say how big the image is (compress it with `zstd` from a file, not a pipe)".into());
    }
    let mut v: u64 = 0;
    for i in (0..fcs_len).rev() {
        v = (v << 8) | h[at + i] as u64;
    }
    if fcs_len == 2 {
        v += 256;
    }
    // A single-segment frame's window is its whole content.
    let window_log = if single { (64 - v.saturating_sub(1).leading_zeros()).max(10) } else { window_log };
    Ok((v, window_log))
}

/// The unpacked size of an .xz file, from the index of each stream (read
/// backwards from the end, so nothing is unpacked).
fn xz_uncompressed_size(f: &mut File) -> Result<u64, String> {
    let len = f.seek(SeekFrom::End(0)).map_err(|e| e.to_string())?;
    let mut pos = len;
    let mut total: u64 = 0;
    let mut streams = 0;
    let read_at = |f: &mut File, at: u64, buf: &mut [u8]| -> Result<(), String> {
        f.seek(SeekFrom::Start(at)).map_err(|e| e.to_string())?;
        f.read_exact(buf).map_err(|e| e.to_string())
    };
    while pos > 0 {
        // Stream padding: zero bytes in groups of four.
        let mut word = [0u8; 4];
        if pos < 12 {
            return Err("the .xz file is damaged".into());
        }
        read_at(f, pos - 4, &mut word)?;
        if word == [0; 4] {
            pos -= 4;
            continue;
        }
        let mut footer = [0u8; 12];
        read_at(f, pos - 12, &mut footer)?;
        if &footer[10..12] != b"YZ" {
            return Err("the .xz file is damaged (no stream footer)".into());
        }
        let backward = (le32(&footer, 4) as u64 + 1) * 4;
        let index_start = (pos - 12).checked_sub(backward).ok_or("the .xz file is damaged")?;
        let mut index = vec![0u8; backward as usize];
        read_at(f, index_start, &mut index)?;
        if index[0] != 0 {
            return Err("the .xz file is damaged (bad index)".into());
        }
        let mut at = 1;
        let varint = |at: &mut usize| -> Result<u64, String> {
            let mut v: u64 = 0;
            for i in 0..9 {
                let b = *index.get(*at).ok_or("the .xz file is damaged")?;
                *at += 1;
                v |= ((b & 0x7F) as u64) << (7 * i);
                if b & 0x80 == 0 {
                    return Ok(v);
                }
            }
            Err("the .xz file is damaged".into())
        };
        let records = varint(&mut at)?;
        let mut blocks: u64 = 0;
        for _ in 0..records {
            let unpadded = varint(&mut at)?;
            let uncompressed = varint(&mut at)?;
            blocks += (unpadded + 3) & !3;
            total += uncompressed;
        }
        pos = index_start.checked_sub(blocks + 12).ok_or("the .xz file is damaged")?;
        streams += 1;
    }
    if streams == 0 {
        return Err("the .xz file is empty".into());
    }
    Ok(total)
}

/// `scripts/usb.sh`'s check: a USB image in out/<base>-hardware/ that is more
/// than an hour older than the newest build in out/<base>/ is probably
/// missing recent work.
fn newer_build(path: &Path, built: u64) -> Option<NewerBuild> {
    let dir = path.parent()?;
    let name = dir.file_name()?.to_string_lossy();
    let base = name.strip_suffix("-hardware")?;
    let sibling: PathBuf = dir.parent()?.join(base);
    let mut best: Option<NewerBuild> = None;
    for entry in std::fs::read_dir(&sibling).ok()? {
        let p = entry.ok()?.path();
        if p.extension().map(|e| e == "raw").unwrap_or(false) {
            let t = std::fs::metadata(&p).ok()?.modified().ok()?.duration_since(UNIX_EPOCH).ok()?.as_secs();
            if best.as_ref().map(|b| t > b.built).unwrap_or(true) {
                best = Some(NewerBuild { path: p.display().to_string(), built: t });
            }
        }
    }
    best.filter(|b| b.built > built + 3600)
}

#[cfg(test)]
pub(crate) mod tests_support {
    /// A Zirah-like disk image of `sectors` 512-byte sectors whose partition
    /// table matches its size, filled with varied bytes after the table.
    pub fn tiny_gpt_image(sectors: u64) -> Vec<u8> {
        let mut d = tiny_gpt(sectors, sectors);
        let mut x: u32 = 0x9E37_79B9;
        for b in d[34 * 512..].iter_mut() {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            *b = x as u8;
        }
        d
    }

    /// A minimal GPT disk image: protective MBR, header, ESP + root x86-64.
    pub fn tiny_gpt(total_sectors: u64, table_sectors: u64) -> Vec<u8> {
        let mut d = vec![0u8; (total_sectors * 512) as usize];
        d[510] = 0x55;
        d[511] = 0xAA;
        let h = 512;
        d[h..h + 8].copy_from_slice(b"EFI PART");
        d[h + 24..h + 32].copy_from_slice(&1u64.to_le_bytes());
        d[h + 32..h + 40].copy_from_slice(&(table_sectors - 1).to_le_bytes());
        d[h + 72..h + 80].copy_from_slice(&2u64.to_le_bytes());
        d[h + 80..h + 84].copy_from_slice(&128u32.to_le_bytes());
        d[h + 84..h + 88].copy_from_slice(&128u32.to_le_bytes());
        let put = |d: &mut Vec<u8>, i: usize, ty: [u8; 16], first: u64, last: u64, name: &str| {
            let at = 1024 + i * 128;
            d[at..at + 16].copy_from_slice(&ty);
            d[at + 32..at + 40].copy_from_slice(&first.to_le_bytes());
            d[at + 40..at + 48].copy_from_slice(&last.to_le_bytes());
            for (k, c) in name.encode_utf16().enumerate() {
                d[at + 56 + 2 * k..at + 58 + 2 * k].copy_from_slice(&c.to_le_bytes());
            }
        };
        // GUIDs in their on-disk (mixed-endian) byte order.
        let esp = [0x28, 0x73, 0x2A, 0xC1, 0x1F, 0xF8, 0xD2, 0x11, 0xBA, 0x4B, 0x00, 0xA0, 0xC9, 0x3E, 0xC9, 0x3B];
        let root = [0xE3, 0xBC, 0x68, 0x4F, 0xCD, 0xE8, 0xB1, 0x4D, 0x96, 0xE7, 0xFB, 0xCA, 0xF9, 0x84, 0xB7, 0x09];
        put(&mut d, 0, esp, 34, 40, "esp");
        put(&mut d, 1, root, 41, table_sectors - 34, "root-x86-64");
        d
    }

    /// [`tiny_gpt_image`] as a sealed Zirah: its second partition is /usr
    /// x86-64, labelled zirah_0.9.9, as `mkosi` makes it.
    pub fn tiny_sealed_image(sectors: u64) -> Vec<u8> {
        let mut d = tiny_gpt_image(sectors);
        let at = 1024 + 128;
        let usr = [0x0C, 0x68, 0x84, 0x84, 0x21, 0x95, 0xC6, 0x48, 0x9C, 0x11, 0xB0, 0x72, 0x06, 0x56, 0xF6, 0x9E];
        d[at..at + 16].copy_from_slice(&usr);
        d[at + 56..at + 128].fill(0);
        for (k, c) in "zirah_0.9.9".encode_utf16().enumerate() {
            d[at + 56 + 2 * k..at + 58 + 2 * k].copy_from_slice(&c.to_le_bytes());
        }
        d
    }

    /// A GUID in its on-disk (mixed-endian) byte order.
    pub fn guid_bytes(s: &str) -> [u8; 16] {
        let hex = s.replace('-', "");
        let h: Vec<u8> = (0..16).map(|i| u8::from_str_radix(&hex[2 * i..2 * i + 2], 16).unwrap()).collect();
        let mut b = [0u8; 16];
        b[..4].copy_from_slice(&[h[3], h[2], h[1], h[0]]);
        b[4..6].copy_from_slice(&[h[5], h[4]]);
        b[6..8].copy_from_slice(&[h[7], h[6]]);
        b[8..].copy_from_slice(&h[8..]);
        b
    }

    /// A Zirah .iso as `scripts/iso-pack.py` lays it out, in `sectors`
    /// 512-byte sectors: a protective MBR and a GPT, the ISO 9660 part
    /// (`iso_blocks` 2048-byte blocks, said in its primary descriptor) in the
    /// first MiB, then the ESP, /usr's signature and hashes, and /usr
    /// (x86-64, zirah_0.9.12) last, at its real size, up to the GPT's copy at
    /// the file's end. Varied bytes in the partitions.
    pub fn tiny_zirah_iso(sectors: u64, iso_blocks: u32) -> Vec<u8> {
        let mut d = vec![0u8; (sectors * 512) as usize];
        let mut x: u32 = 0x1234_5679;
        for b in d[2048 * 512..].iter_mut() {
            x ^= x << 13;
            x ^= x >> 17;
            x ^= x << 5;
            *b = x as u8;
        }
        // Protective MBR: one 0xEE partition over the disk.
        d[446 + 4] = 0xEE;
        d[446 + 8..446 + 12].copy_from_slice(&1u32.to_le_bytes());
        d[446 + 12..446 + 16].copy_from_slice(&((sectors - 1) as u32).to_le_bytes());
        d[510] = 0x55;
        d[511] = 0xAA;
        let h = 512;
        d[h..h + 8].copy_from_slice(b"EFI PART");
        d[h + 24..h + 32].copy_from_slice(&1u64.to_le_bytes());
        d[h + 32..h + 40].copy_from_slice(&(sectors - 1).to_le_bytes());
        d[h + 72..h + 80].copy_from_slice(&2u64.to_le_bytes());
        d[h + 80..h + 84].copy_from_slice(&128u32.to_le_bytes());
        d[h + 84..h + 88].copy_from_slice(&128u32.to_le_bytes());
        let parts = [
            ("C12A7328-F81F-11D2-BA4B-00A0C93EC93B", 2048, 4095, "esp"),
            ("E7BB33FB-06CF-4E81-8273-E543B413E2E2", 4096, 4127, "zirah_0.9.12_verity_sig"),
            ("77FF5F63-E7B6-4633-ACF4-1565B864C0E6", 4128, 4255, "zirah_0.9.12_verity"),
            ("8484680C-9521-48C6-9C11-B0720656F69E", 4256, sectors - 34, "zirah_0.9.12"),
        ];
        for (i, (ty, first, last, name)) in parts.iter().enumerate() {
            let at = 1024 + i * 128;
            d[at..at + 16].copy_from_slice(&guid_bytes(ty));
            d[at + 16] = i as u8 + 1; // a partition UUID of its own
            d[at + 32..at + 40].copy_from_slice(&(*first as u64).to_le_bytes());
            d[at + 40..at + 48].copy_from_slice(&last.to_le_bytes());
            for (k, c) in name.encode_utf16().enumerate() {
                d[at + 56 + 2 * k..at + 58 + 2 * k].copy_from_slice(&c.to_le_bytes());
            }
        }
        // The ISO 9660 part: the primary descriptor at 32 KiB, a terminator after it.
        let p = 16 * 2048;
        d[p] = 1;
        d[p + 1..p + 6].copy_from_slice(b"CD001");
        d[p + 6] = 1;
        let mut label = [b' '; 32];
        label[..19].copy_from_slice(b"ZIRAH_0_9_12_X86_64");
        d[p + 40..p + 72].copy_from_slice(&label);
        d[p + 80..p + 84].copy_from_slice(&iso_blocks.to_le_bytes());
        d[p + 84..p + 88].copy_from_slice(&iso_blocks.to_be_bytes());
        d[p + 128..p + 130].copy_from_slice(&2048u16.to_le_bytes());
        d[p + 813..p + 829].copy_from_slice(b"2026122912000000");
        let t = 17 * 2048;
        d[t] = 255;
        d[t + 1..t + 6].copy_from_slice(b"CD001");
        d
    }

    /// A minimal ISO 9660 image that says it holds `blocks` 2048-byte blocks,
    /// in a file of `file_blocks`. `hybrid`: with an MBR (the ISO, and an EFI
    /// partition) as USB-ready ISOs have. Made 1 Dec 2026 09:30 at UTC+1.
    pub fn tiny_iso(blocks: u32, file_blocks: usize, hybrid: bool) -> Vec<u8> {
        let mut d = vec![0u8; file_blocks * 2048];
        if hybrid {
            d[510] = 0x55;
            d[511] = 0xAA;
            d[446 + 12..446 + 16].copy_from_slice(&(blocks * 4).to_le_bytes());
            d[462 + 4] = 0xEF;
            d[462 + 8..462 + 12].copy_from_slice(&64u32.to_le_bytes());
            d[462 + 12..462 + 16].copy_from_slice(&8u32.to_le_bytes());
        }
        let p = 16 * 2048;
        d[p] = 1;
        d[p + 1..p + 6].copy_from_slice(b"CD001");
        d[p + 6] = 1;
        let mut label = [b' '; 32];
        label[..13].copy_from_slice(b"TEST LIVE 1.0");
        d[p + 40..p + 72].copy_from_slice(&label);
        d[p + 80..p + 84].copy_from_slice(&blocks.to_le_bytes());
        d[p + 84..p + 88].copy_from_slice(&blocks.to_be_bytes());
        d[p + 128..p + 130].copy_from_slice(&2048u16.to_le_bytes());
        d[p + 813..p + 829].copy_from_slice(b"2026120109300000");
        d[p + 829] = 4;
        let t = 17 * 2048;
        d[t] = 255;
        d[t + 1..t + 6].copy_from_slice(b"CD001");
        d
    }
}

#[cfg(test)]
mod tests {
    use super::tests_support::{tiny_gpt, tiny_iso};
    use super::*;

    #[test]
    fn reads_a_usb_ready_iso() {
        let dir = std::env::temp_dir().join(format!("fxusb-iso-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("live.iso");
        std::fs::write(&p, tiny_iso(64, 64, true)).unwrap();
        let info = inspect(&p).unwrap();
        let iso = info.iso.as_ref().expect("an ISO");
        assert_eq!(iso.label, "TEST LIVE 1.0");
        assert_eq!(iso.volume_bytes, 64 * 2048);
        assert!(iso.usb_ready && iso.uefi);
        assert!(!info.zirah && !info.incomplete);
        // 1 Dec 2026 09:30 at UTC+1, not the file's date
        assert_eq!(info.built, 1_796_113_800);

        // Cut short, as a download that stopped early
        std::fs::write(&p, tiny_iso(64, 40, true)).unwrap();
        let info = inspect(&p).unwrap();
        assert!(info.incomplete);
        assert_eq!(info.described_bytes(), 64 * 2048);
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn refuses_a_dvd_only_iso() {
        let dir = std::env::temp_dir().join(format!("fxusb-dvd-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("install.iso");
        std::fs::write(&p, tiny_iso(64, 64, false)).unwrap();
        assert_eq!(inspect(&p).unwrap_err().code, FailCode::NotForUsb);
        // UDF only, as some DVD images are
        let mut udf = vec![0u8; 64 * 2048];
        udf[16 * 2048 + 1..16 * 2048 + 6].copy_from_slice(b"BEA01");
        udf[17 * 2048 + 1..17 * 2048 + 6].copy_from_slice(b"NSR02");
        udf[18 * 2048 + 1..18 * 2048 + 6].copy_from_slice(b"TEA01");
        std::fs::write(&p, udf).unwrap();
        assert_eq!(inspect(&p).unwrap_err().code, FailCode::NotForUsb);
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn reads_a_zirah_gpt() {
        let img = tiny_gpt(128, 128);
        let g = parse_gpt(&img).expect("gpt");
        assert_eq!(g.sector_size, 512);
        assert_eq!(g.partitions.len(), 2);
        assert_eq!(g.partitions[0].type_guid, ESP);
        assert_eq!(g.partitions[1].name, "root-x86-64");
        assert_eq!(g.disk_bytes, 128 * 512);
    }

    #[test]
    fn a_sealed_zirah_needs_room_for_its_data() {
        let dir = std::env::temp_dir().join(format!("fxusb-need-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("zirah_0.9.9.raw");
        // 2 MiB + 3 sectors: the last partition ends 34 sectors before the
        // end, as GPT leaves room for its copy there.
        let sectors = 4096 + 3;
        std::fs::write(&p, tests_support::tiny_sealed_image(sectors)).unwrap();
        let info = inspect(&p).unwrap();
        assert!(info.zirah);
        assert_eq!(info.arch.as_deref(), Some("x86_64"));
        // /usr is its last partition, so the stick's first start grows it to
        // a 4 GiB slot from where it starts, then makes the data partition.
        let grown = 41 * 512 + ZIRAH_USR_SLOT;
        assert_eq!(info.stick_need, grown.div_ceil(4096) * 4096 + ZIRAH_DATA_MIN + (1 << 20));
        assert!(info.stick_need > info.size + ZIRAH_DATA_MIN);
        assert!(usr_grows(info.gpt.as_ref()));

        // /usr not last: from where the last partition ends, as before.
        let mut d = tests_support::tiny_sealed_image(sectors);
        d[1024 + 40..1024 + 48].copy_from_slice(&(sectors - 34).to_le_bytes()); // the ESP last
        d[1024 + 32..1024 + 40].copy_from_slice(&(sectors - 100).to_le_bytes());
        d[1024 + 128 + 40..1024 + 128 + 48].copy_from_slice(&(sectors - 101).to_le_bytes());
        std::fs::write(&p, d).unwrap();
        let info = inspect(&p).unwrap();
        let end = (sectors - 33) * 512;
        assert_eq!(info.stick_need, end.div_ceil(4096) * 4096 + ZIRAH_DATA_MIN + (1 << 20));
        assert!(!usr_grows(info.gpt.as_ref()));

        // Any other image needs only its own size: a GPT without Zirah's
        // /usr, a /usr not labelled zirah_, and no partition table at all.
        std::fs::write(&p, tests_support::tiny_gpt_image(sectors)).unwrap();
        let info = inspect(&p).unwrap();
        assert_eq!(info.stick_need, info.size);
        let mut other = tests_support::tiny_sealed_image(sectors);
        other[1024 + 128 + 56] = b'x';
        std::fs::write(&p, other).unwrap();
        assert_eq!(inspect(&p).unwrap().stick_need, sectors * 512);
        std::fs::write(&p, b"hello, this is not a disk").unwrap();
        assert_eq!(inspect(&p).unwrap().stick_need, 25);
        std::fs::remove_dir_all(&dir).ok();
    }

    // ZIRAH_DATA_MIN is the stick's own minimum for its data partition, in
    // the image's partition definitions (when this runs in Zirah's tree).
    #[test]
    fn data_min_matches_the_sticks_definition() {
        let conf = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/repart.d/50-root.conf");
        let Ok(text) = std::fs::read_to_string(&conf) else { return };
        let min = text.lines().find_map(|l| l.strip_prefix("SizeMinBytes=")).expect("SizeMinBytes= in 50-root.conf");
        let bytes = match min.trim().strip_suffix('G') {
            Some(g) => g.parse::<u64>().unwrap() << 30,
            None => min.trim().strip_suffix('M').expect("a size in G or M").parse::<u64>().unwrap() << 20,
        };
        assert_eq!(bytes, ZIRAH_DATA_MIN, "{} says {min}", conf.display());
    }

    // ZIRAH_USR_SLOT is the stick's own size for /usr's slot A.
    #[test]
    fn usr_slot_matches_the_sticks_definition() {
        let conf = Path::new(env!("CARGO_MANIFEST_DIR")).join("../../mkosi/mkosi.profiles/sealed/mkosi.extra/usr/lib/repart.d/20-usr-a.conf");
        let Ok(text) = std::fs::read_to_string(&conf) else { return };
        let max = text.lines().find_map(|l| l.strip_prefix("SizeMaxBytes=")).expect("SizeMaxBytes= in 20-usr-a.conf");
        let g: u64 = max.trim().strip_suffix('G').expect("a size in G").parse().unwrap();
        assert_eq!(g << 30, ZIRAH_USR_SLOT, "{} says {max}", conf.display());
    }

    #[test]
    fn knows_a_zirah_iso_as_zirah() {
        let dir = std::env::temp_dir().join(format!("fxusb-ziso-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("zirah_0.9.12_x86-64.iso");
        // 4 MiB; the ISO 9660 part says it's the first MiB, as xorriso's is.
        let sectors = 8192;
        std::fs::write(&p, tests_support::tiny_zirah_iso(sectors, 512)).unwrap();
        let info = inspect(&p).unwrap();
        assert!(info.zirah, "a Zirah .iso is Zirah");
        assert_eq!(info.arch.as_deref(), Some("x86_64"));
        let iso = info.iso.as_ref().expect("and an ISO");
        assert_eq!(iso.label, "ZIRAH_0_9_12_X86_64");
        assert!(iso.usb_ready && iso.uefi);
        assert!(!info.incomplete);
        assert_eq!(info.compression, Compression::None);
        assert_eq!(info.precheck, Precheck::None, "nothing to unpack, and no description beside it");
        assert_eq!(info.described_bytes(), sectors * 512);
        let g = info.gpt.as_ref().unwrap();
        assert_eq!(g.partitions.len(), 4);
        assert_eq!(g.partitions[3].name, "zirah_0.9.12");
        // The stick: /usr's start + its 4 GiB slot, the data partition and 1 MiB.
        assert!(usr_grows(Some(g)));
        assert_eq!(info.stick_need, (4256 * 512 + ZIRAH_USR_SLOT).div_ceil(4096) * 4096 + ZIRAH_DATA_MIN + (1 << 20));

        // Cut short: the GPT says more than the file holds, though the ISO
        // part is all there. Another system's ISO is judged by its ISO size
        // alone; Zirah's by both.
        let full = tests_support::tiny_zirah_iso(sectors, 512);
        std::fs::write(&p, &full[..(sectors as usize / 2) * 512]).unwrap();
        let info = inspect(&p).unwrap();
        assert!(info.zirah && info.incomplete);
        assert_eq!(info.described_bytes(), sectors * 512);
        let mut other = full.clone();
        other[1024 + 3 * 128..1024 + 3 * 128 + 16].copy_from_slice(&tests_support::guid_bytes("EBD0A0A2-B9E5-4433-87C0-68B6B72699C7"));
        std::fs::write(&p, &other[..(sectors as usize / 2) * 512]).unwrap();
        let info = inspect(&p).unwrap();
        assert!(!info.zirah && info.iso.is_some() && !info.incomplete);
        // The ISO part itself cut short
        std::fs::write(&p, tests_support::tiny_zirah_iso(sectors, 4096)).unwrap();
        assert!(inspect(&p).unwrap().incomplete);
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn room_on_the_stick_for_each_layout() {
        let part = |ty: &str, first: u64, last: u64, name: &str| Partition { type_guid: ty.into(), name: name.into(), first_lba: first, last_lba: last };
        let usr = "8484680C-9521-48C6-9C11-B0720656F69E";
        let mib = |m: u64| m * 2048; // in 512-byte sectors
        let gpt = |parts: Vec<Partition>| Gpt { sector_size: 512, disk_bytes: 0, partitions: parts };
        let need = |end: u64| end.div_ceil(4096) * 4096 + ZIRAH_DATA_MIN + (1 << 20);
        // 0.9.12's x86-64 .iso: ESP 90 MiB at 1 MiB, signature, hashes, /usr 2,037 MB last.
        let usr_start = mib(1) + mib(90) + 32 + mib(16);
        let usr_sectors = 2_037_059_584 / 512;
        let iso = gpt(vec![
            part(ESP, mib(1), mib(91) - 1, "esp"),
            part("E7BB33FB-06CF-4E81-8273-E543B413E2E2", mib(91), mib(91) + 31, "zirah_0.9.12_verity_sig"),
            part("77FF5F63-E7B6-4633-ACF4-1565B864C0E6", mib(91) + 32, usr_start - 1, "zirah_0.9.12_verity"),
            part(usr, usr_start, usr_start + usr_sectors - 1, "zirah_0.9.12"),
        ]);
        let size = (usr_start + usr_sectors + 33) * 512;
        let n = stick_need(Some(&iso), size);
        assert_eq!(n, need(usr_start * 512 + ZIRAH_USR_SLOT));
        assert!(n > 5_400_000_000 && n < 5_600_000_000, "about 5.5 GB: {n}");
        assert!(n as f64 <= 8.0 * 0.93e9, "any 8 GB stick");
        // Today's raw image: /usr last and already 4 GiB: the same as from its end.
        let mut raw = iso.clone();
        raw.partitions[3].last_lba = usr_start + (ZIRAH_USR_SLOT / 512) - 1;
        assert!(!usr_grows(Some(&raw)));
        assert_eq!(stick_need(Some(&raw), 0), need(usr_start * 512 + ZIRAH_USR_SLOT));
        // /usr not last: from the end of the last partition.
        let mut first = iso.clone();
        first.partitions[3].first_lba = mib(1);
        first.partitions[3].last_lba = mib(1) + usr_sectors - 1;
        first.partitions[0].first_lba = mib(1) + usr_sectors;
        first.partitions[0].last_lba = mib(1) + usr_sectors + mib(90) - 1;
        assert!(!usr_grows(Some(&first)));
        assert_eq!(stick_need(Some(&first), size), need((mib(1) + usr_sectors + mib(90)) * 512));
        // Not a sealed Zirah: its own size.
        let mut other = iso.clone();
        other.partitions[3].name = "root".into();
        assert_eq!(stick_need(Some(&other), size), size);
        assert_eq!(stick_need(None, size), size);
    }

    #[test]
    fn spots_an_incomplete_image() {
        let dir = std::env::temp_dir().join(format!("fxusb-img-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("short.raw");
        // The table describes 256 sectors, the file holds 128.
        std::fs::write(&p, tiny_gpt(128, 256)).unwrap();
        let info = inspect(&p).unwrap();
        assert!(info.incomplete);
        assert!(info.zirah);
        assert_eq!(info.arch.as_deref(), Some("x86_64"));
        std::fs::write(&p, tiny_gpt(128, 128)).unwrap();
        assert!(!inspect(&p).unwrap().incomplete);
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn not_a_disk_image() {
        let dir = std::env::temp_dir().join(format!("fxusb-txt-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let p = dir.join("notes.img");
        std::fs::write(&p, b"hello, this is not a disk").unwrap();
        let info = inspect(&p).unwrap();
        assert!(!info.zirah && info.gpt.is_none() && !info.incomplete);
        std::fs::remove_dir_all(&dir).ok();
    }

    #[cfg(feature = "compressed")]
    #[test]
    fn sizes_inside_zstd_and_xz() {
        use std::io::Write;
        let dir = std::env::temp_dir().join(format!("fxusb-z-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let raw = tiny_gpt(2048, 2048);
        let z = dir.join("a.raw.zst");
        let mut enc = zstd::stream::write::Encoder::new(File::create(&z).unwrap(), 3).unwrap();
        enc.set_pledged_src_size(Some(raw.len() as u64)).unwrap();
        enc.include_contentsize(true).unwrap();
        enc.write_all(&raw).unwrap();
        enc.finish().unwrap();
        let info = inspect(&z).unwrap();
        assert_eq!(info.compression, Compression::Zstd);
        assert_eq!(info.size, raw.len() as u64);
        assert!(info.zirah);

        let x = dir.join("a.raw.xz");
        let mut enc = liblzma::write::XzEncoder::new(File::create(&x).unwrap(), 6);
        enc.write_all(&raw).unwrap();
        enc.finish().unwrap();
        let info = inspect(&x).unwrap();
        assert_eq!(info.compression, Compression::Xz);
        assert_eq!(info.size, raw.len() as u64);
        assert!(info.zirah);
        std::fs::remove_dir_all(&dir).ok();
    }

    #[test]
    fn warns_about_a_newer_build() {
        let root = std::env::temp_dir().join(format!("fxusb-out-{}", std::process::id()));
        let hw = root.join("x86-64-hardware");
        let vm = root.join("x86-64");
        std::fs::create_dir_all(&hw).unwrap();
        std::fs::create_dir_all(&vm).unwrap();
        let img = hw.join("zirah_0.0.1.raw");
        std::fs::write(&img, tiny_gpt(64, 64)).unwrap();
        std::fs::write(vm.join("zirah_0.0.1.raw"), b"x").unwrap();
        let built = std::fs::metadata(&img).unwrap().modified().unwrap().duration_since(UNIX_EPOCH).unwrap().as_secs();
        // Same age: no warning. Two hours older: warning.
        assert!(newer_build(&img, built).is_none());
        assert!(newer_build(&img, built - 7200).is_some());
        std::fs::remove_dir_all(&root).ok();
    }
}
