//! Writing an image to a stick, then reading it back to check every byte.

use crate::disks::{self, Disk, LARGE_DISK};
use crate::image::{self, read_full, ImageInfo};
use crate::platform;
use crate::{human_size, FailCode, Failure};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::PathBuf;
use std::sync::atomic::{AtomicBool, Ordering};
use std::time::{Duration, Instant, UNIX_EPOCH};

/// Bytes per write. Also the unit in which a mismatch is located.
pub const CHUNK: usize = 4 << 20;

/// What the person chose and confirmed.
#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Job {
    pub image: PathBuf,
    pub disk: Disk,
    /// The short name the person typed; checked again here.
    pub typed: String,
    #[serde(default)]
    pub allow_large: bool,
    #[serde(default = "yes")]
    pub verify: bool,
}

fn yes() -> bool {
    true
}

#[derive(Debug, Clone, Copy, Serialize, Deserialize, PartialEq, Eq)]
#[serde(rename_all = "camelCase")]
pub enum Stage {
    /// Waiting for the system's permission prompt.
    Permission,
    /// Unmounting, clearing the old partition table.
    Preparing,
    Writing,
    Verifying,
    Ejecting,
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(tag = "type", rename_all = "camelCase")]
pub enum Event {
    Stage { stage: Stage },
    Progress { stage: Stage, done: u64, total: u64, rate: f64 },
    Done(Summary),
    Failed(Failure),
}

#[derive(Debug, Clone, Serialize, Deserialize)]
#[serde(rename_all = "camelCase")]
pub struct Summary {
    /// SHA-256 of the image's bytes (unpacked), as written.
    pub sha256: String,
    pub bytes: u64,
    /// The stick was read back and matched.
    pub verified: bool,
    pub disk_name: String,
}

/// The checks made before anything is touched. Returns the image's details.
pub fn check(job: &Job) -> Result<ImageInfo, Failure> {
    if !disks::confirm_matches(&job.typed, &job.disk.short_name) {
        return Err(Failure::new(FailCode::NotConfirmed, format!("Type {} to confirm. Nothing was written.", job.disk.short_name)));
    }
    let info = image::inspect(&job.image)?;
    if info.incomplete {
        let table = info.described_bytes();
        return Err(Failure::new(
            FailCode::ImageIncomplete,
            "This image looks incomplete, or is still being built. Nothing was written.",
        )
        .detail(format!("{} {} but the image holds {}", if info.iso.is_some() { "the ISO says it holds" } else { "its partition table describes" }, human_size(table), human_size(info.size))));
    }
    let need = info.stick_need.max(info.size);
    if need > job.disk.size {
        // A sealed Zirah also needs room for the data partition its first
        // start makes, or it stops there with "too small" on the screen.
        if need > info.size {
            // In MB where the two would read the same in GB.
            let (has, needs) = match (human_size(job.disk.size), human_size(need)) {
                (a, b) if a == b => (format!("{} MB", job.disk.size / 1_000_000), format!("{} MB", need.div_ceil(1_000_000))),
                ab => ab,
            };
            let detail = if image::usr_grows(info.gpt.as_ref()) {
                // A Zirah .iso: its system grows to its full room at the first start.
                format!(
                    "The stick holds {has}. Zirah itself is {}. When it first starts from the stick, it takes {} for its system, so later versions fit. It also makes a place of at least {} for your files and settings.",
                    human_size(info.size),
                    human_size(image::ZIRAH_USR_SLOT),
                    human_size(image::ZIRAH_DATA_MIN)
                )
            } else {
                format!(
                    "The stick holds {has}. Zirah itself is {}, and the first time it starts from the stick it makes a place of at least {} there for your files and settings.",
                    human_size(info.size),
                    human_size(image::ZIRAH_DATA_MIN)
                )
            };
            return Err(Failure::new(
                FailCode::TooSmall,
                format!("“{}” is too small for Zirah, which needs {needs} on the stick. Use a stick of {} or more.", job.disk.name, stick_size_for(need)),
            )
            .detail(detail));
        }
        return Err(Failure::new(
            FailCode::TooSmall,
            format!("“{}” is too small: the image needs {}.", job.disk.name, human_size(info.size)),
        ));
    }
    if job.disk.size > LARGE_DISK && !job.allow_large {
        return Err(Failure::new(
            FailCode::TooLarge,
            format!("“{}” is {}, which is big for a USB stick. Allow disks over 300 GB to use it.", job.disk.name, human_size(job.disk.size)),
        ));
    }
    Ok(info)
}

/// The smallest usual stick size that holds `bytes` (sticks hold a bit less
/// than their label says), as the window's `stickFor` says it.
fn stick_size_for(bytes: u64) -> String {
    [1u64, 2, 4, 8, 16, 32, 64, 128, 256]
        .iter()
        .find(|&&n| n as f64 * 0.93e9 >= bytes as f64)
        .map(|n| format!("{n} GB"))
        .unwrap_or_else(|| human_size(bytes))
}

/// Opens the stick for writing: the platform's way for real disks (asking for
/// permission, unmounting), or the file for a test target.
pub fn open_target(disk: &Disk) -> Result<platform::Opened, Failure> {
    if disk.test {
        let file = std::fs::OpenOptions::new()
            .read(true)
            .write(true)
            .open(&disk.id)
            .map_err(|e| Failure::io("The test target couldn’t be opened", &e))?;
        platform::no_cache(&file);
        return Ok(platform::Opened { file, align: 4096, guard: None });
    }
    platform::open_disk(disk)
}

/// A buffer whose start is aligned, as unbuffered disk I/O needs.
struct AlignedBuf {
    raw: Vec<u8>,
    off: usize,
    len: usize,
}

impl AlignedBuf {
    fn new(len: usize, align: usize) -> Self {
        let raw = vec![0u8; len + align];
        let off = raw.as_ptr().align_offset(align);
        AlignedBuf { raw, off, len }
    }
    fn buf(&mut self) -> &mut [u8] {
        &mut self.raw[self.off..self.off + self.len]
    }
}

fn round_up(n: usize, to: usize) -> usize {
    n.div_ceil(to) * to
}

struct Meter {
    stage: Stage,
    total: u64,
    start: Instant,
    last: Instant,
}

impl Meter {
    fn new(stage: Stage, total: u64) -> Self {
        let now = Instant::now();
        Meter { stage, total, start: now, last: now - Duration::from_secs(1) }
    }
    fn tick(&mut self, done: u64, emit: &mut dyn FnMut(Event)) {
        let now = Instant::now();
        if now.duration_since(self.last) < Duration::from_millis(200) && done < self.total {
            return;
        }
        self.last = now;
        let secs = now.duration_since(self.start).as_secs_f64().max(0.001);
        emit(Event::Progress { stage: self.stage, done, total: self.total, rate: done as f64 / secs });
    }
}

/// Sizes and change times of the image's files (all parts of a split one).
pub fn file_stamp(info: &ImageInfo) -> Option<Vec<(u64, u64)>> {
    image::files(info)
        .iter()
        .map(|p| {
            let m = std::fs::metadata(p).ok()?;
            Some((m.len(), m.modified().ok()?.duration_since(UNIX_EPOCH).ok()?.as_millis() as u64))
        })
        .collect()
}

/// Writes the image and reads it back. Emits stage and progress events; the
/// caller reports the result. The stick is only opened after every check
/// passes, and only the disk the person confirmed is ever opened.
pub fn run(job: &Job, cancel: &AtomicBool, emit: &mut dyn FnMut(Event)) -> Result<Summary, Failure> {
    let info = check(job)?;
    let disk = disks::recheck(&job.disk)?;
    let stamp = file_stamp(&info);

    emit(Event::Stage { stage: Stage::Permission });
    let opened = open_target(&disk)?;
    let align = opened.align.max(512);
    let mut dev = opened.file;
    if cancel.load(Ordering::SeqCst) {
        return Err(cancelled(false));
    }

    emit(Event::Stage { stage: Stage::Preparing });
    clear_old_backup_gpt(&mut dev, &disk, &info, align)?;

    emit(Event::Stage { stage: Stage::Writing });
    let (sha256, crcs) = write_image(&mut dev, &info, align, cancel, emit)?;
    if file_stamp(&info) != stamp {
        return Err(Failure::new(FailCode::ImageChanged, "The image changed while it was being written, so the stick may hold a mix. Write it again."));
    }
    // A release's image must be the one its description names (and Zirah signed).
    if let Some(l) = info.listed.as_ref().filter(|l| l.raw_sha256 != sha256) {
        return Err(Failure::new(
            FailCode::PartDamaged,
            if l.signed { "What was written isn’t the image Zirah signed. Write it again." } else { "What was written isn’t the image its description names. Write it again." },
        )
        .detail(format!("described {}, written {sha256}", l.raw_sha256)));
    }

    let mut verified = false;
    if job.verify {
        emit(Event::Stage { stage: Stage::Verifying });
        platform::before_read_back(&dev);
        match verify(&mut dev, &info, align, &crcs, &sha256, cancel, emit) {
            Ok(()) => verified = true,
            // "Skip the check": Zirah is written, just not checked.
            Err(f) if f.code == FailCode::Cancelled => {}
            Err(f) => return Err(f),
        }
    }

    emit(Event::Stage { stage: Stage::Ejecting });
    drop(dev);
    drop(opened.guard);
    if !disk.test {
        platform::finish_disk(&disk);
    }
    Ok(Summary { sha256, bytes: info.size, verified, disk_name: disk.name })
}

fn cancelled(started: bool) -> Failure {
    if started {
        Failure::new(FailCode::Cancelled, "Writing was stopped. The stick won’t start a PC until it’s written again.")
    } else {
        Failure::new(FailCode::Cancelled, "Stopped before anything was written.")
    }
}

/// A stick that held a GPT disk before has its old backup table at its very
/// end. Firmware and tools read the new primary table first, but a stale
/// backup confuses some of them, so the last MiB is cleared.
fn clear_old_backup_gpt(dev: &mut File, disk: &Disk, info: &ImageInfo, align: usize) -> Result<(), Failure> {
    const TAIL: u64 = 1 << 20;
    let end = disk.size - disk.size % align as u64;
    if end < info.size + TAIL {
        return Ok(());
    }
    let mut zeros = AlignedBuf::new(TAIL as usize, align);
    dev.seek(SeekFrom::Start(end - TAIL)).map_err(|e| Failure::io("The stick couldn’t be prepared", &e))?;
    dev.write_all(zeros.buf()).map_err(|e| Failure::io("The stick couldn’t be prepared", &e))?;
    Ok(())
}

fn write_image(
    dev: &mut File,
    info: &ImageInfo,
    align: usize,
    cancel: &AtomicBool,
    emit: &mut dyn FnMut(Event),
) -> Result<(String, Vec<u32>), Failure> {
    let mut src = image::open_reader(info).map_err(|e| Failure::new(FailCode::ImageUnreadable, "The image couldn’t be read.").detail(e.to_string()))?;
    let mut buf = AlignedBuf::new(CHUNK, align);
    let mut hasher = Sha256::new();
    let mut crcs = Vec::with_capacity((info.size as usize).div_ceil(CHUNK));
    let mut meter = Meter::new(Stage::Writing, info.size);
    let mut done: u64 = 0;
    dev.seek(SeekFrom::Start(0)).map_err(|e| Failure::io("The stick couldn’t be written", &e))?;
    loop {
        if cancel.load(Ordering::SeqCst) {
            return Err(cancelled(true));
        }
        let b = buf.buf();
        let n = read_full(&mut src, b).map_err(|e| Failure::new(FailCode::ImageUnreadable, "The image couldn’t be read.").detail(e.to_string()))?;
        if n == 0 {
            break;
        }
        if done + n as u64 > info.size {
            return Err(Failure::new(FailCode::ImageChanged, "The image is bigger than it said. Nothing more was written."));
        }
        hasher.update(&b[..n]);
        crcs.push(crc32fast::hash(&b[..n]));
        // Unbuffered writes must be whole sectors: pad the last piece with zeros.
        let wn = round_up(n, align);
        b[n..wn].fill(0);
        dev.write_all(&b[..wn]).map_err(|e| Failure::io("Writing to the stick failed", &e))?;
        done += n as u64;
        meter.tick(done, emit);
        if n < b.len() {
            break;
        }
    }
    if done != info.size {
        return Err(Failure::new(FailCode::ImageChanged, "The image ended early, so the stick isn’t complete. Write it again.")
            .detail(format!("wrote {done} of {} bytes", info.size)));
    }
    dev.flush().ok();
    platform::sync(dev).map_err(|e| Failure::io("The stick couldn’t finish writing", &e))?;
    Ok((hex(&hasher.finalize()), crcs))
}

fn verify(
    dev: &mut File,
    info: &ImageInfo,
    align: usize,
    crcs: &[u32],
    sha256: &str,
    cancel: &AtomicBool,
    emit: &mut dyn FnMut(Event),
) -> Result<(), Failure> {
    let mut buf = AlignedBuf::new(CHUNK, align);
    let mut hasher = Sha256::new();
    let mut meter = Meter::new(Stage::Verifying, info.size);
    let mut done: u64 = 0;
    dev.seek(SeekFrom::Start(0)).map_err(|e| Failure::io("The stick couldn’t be read back", &e))?;
    for (i, crc) in crcs.iter().enumerate() {
        if cancel.load(Ordering::SeqCst) {
            return Err(Failure::new(FailCode::Cancelled, "The check was stopped. Zirah was written, but not checked."));
        }
        let want = (info.size - done).min(CHUNK as u64) as usize;
        let b = buf.buf();
        let rn = round_up(want, align);
        dev.read_exact(&mut b[..rn]).map_err(|e| Failure::io("The stick couldn’t be read back", &e))?;
        hasher.update(&b[..want]);
        if crc32fast::hash(&b[..want]) != *crc {
            return Err(mismatch(done, i));
        }
        done += want as u64;
        meter.tick(done, emit);
    }
    let read_back = hex(&hasher.finalize());
    if read_back != sha256 {
        return Err(mismatch(0, 0).detail(format!("image {sha256}, stick {read_back}")));
    }
    Ok(())
}

fn mismatch(offset: u64, block: usize) -> Failure {
    let mut f = Failure::new(
        FailCode::Mismatch,
        format!(
            "At {}, what was read back differs from what was written. The stick may be worn out, or a fake that reports more space than it has.",
            human_size(offset)
        ),
    );
    f.offset = Some(offset);
    f.detail(format!("first difference in the 4 MiB block at byte {offset} (block {block})"))
}

fn hex(bytes: &[u8]) -> String {
    bytes.iter().map(|b| format!("{b:02x}")).collect()
}

#[cfg(test)]
mod tests {
    use super::*;
    use crate::image::tests_support::tiny_gpt_image;

    fn target(dir: &std::path::Path, size: u64) -> Disk {
        let p = dir.join("stick.img");
        let f = File::create(&p).unwrap();
        f.set_len(size).unwrap();
        Disk {
            id: p.display().to_string(),
            short_name: "test".into(),
            display_id: "test file".into(),
            name: "Test stick".into(),
            size,
            bus: "File".into(),
            volumes: vec![],
            fingerprint: format!("file:{}:{}", p.display(), size),
            test: true,
        }
    }

    fn job(image: PathBuf, disk: Disk) -> Job {
        Job { image, disk, typed: "test".into(), allow_large: false, verify: true }
    }

    // The test target is found through ZIRAH_USB_TEST_TARGET, so these tests
    // run one at a time inside one test.
    #[test]
    fn write_verify_and_refusals() {
        let dir = std::env::temp_dir().join(format!("fxusb-w-{}", std::process::id()));
        std::fs::create_dir_all(&dir).unwrap();
        let img = dir.join("zirah.raw");
        // 9 MiB + 3 sectors: several chunks and an unaligned tail.
        let data = tiny_gpt_image(9 * 2048 + 3);
        std::fs::write(&img, &data).unwrap();
        let disk = target(&dir, 64 << 20);
        std::env::set_var("ZIRAH_USB_TEST_TARGET", &disk.id);
        let disk = disks::test_target().unwrap();

        // Written and read back.
        let cancel = AtomicBool::new(false);
        let mut stages = vec![];
        let s = run(&job(img.clone(), disk.clone()), &cancel, &mut |e| {
            if let Event::Stage { stage } = e {
                stages.push(stage)
            }
        })
        .expect("write");
        assert!(s.verified);
        assert_eq!(s.bytes, data.len() as u64);
        assert_eq!(s.sha256, hex(&Sha256::digest(&data)));
        let on_stick = std::fs::read(&disk.id).unwrap();
        assert_eq!(&on_stick[..data.len()], &data[..]);
        assert_eq!(stages, vec![Stage::Permission, Stage::Preparing, Stage::Writing, Stage::Verifying, Stage::Ejecting]);

        // A bad read-back is found, and where.
        let opened = open_target(&disk).unwrap();
        let mut dev = opened.file;
        let info = image::inspect(&img).unwrap();
        let (sha, crcs) = write_image(&mut dev, &info, 4096, &cancel, &mut |_| {}).unwrap();
        dev.seek(SeekFrom::Start(CHUNK as u64 + 100)).unwrap();
        dev.write_all(&[0xFF; 4096]).unwrap();
        dev.sync_all().unwrap();
        let err = verify(&mut dev, &info, 4096, &crcs, &sha, &cancel, &mut |_| {}).unwrap_err();
        assert_eq!(err.code, FailCode::Mismatch);
        assert_eq!(err.offset, Some(CHUNK as u64));
        drop(dev);

        // Wrong typed name: nothing is opened.
        let mut j = job(img.clone(), disk.clone());
        j.typed = "disk4".into();
        assert_eq!(run(&j, &cancel, &mut |_| {}).unwrap_err().code, FailCode::NotConfirmed);

        // Too small.
        let mut small = disk.clone();
        small.size = 1 << 20;
        assert_eq!(check(&job(img.clone(), small)).unwrap_err().code, FailCode::TooSmall);

        // A sealed Zirah also needs room for the data partition its first
        // start makes: a stick that holds the image but not that is refused,
        // in Zirah's own words, and one of just the right size is fine.
        let sealed = dir.join("zirah_0.9.9.raw");
        let mut d = crate::image::tests_support::tiny_sealed_image(9 * 2048 + 3);
        // /usr not its last partition: the data partition comes after the end.
        let s = 9 * 2048 + 3u64;
        d[1024 + 32..1024 + 40].copy_from_slice(&(s - 100).to_le_bytes());
        d[1024 + 40..1024 + 48].copy_from_slice(&(s - 34).to_le_bytes());
        d[1024 + 128 + 40..1024 + 128 + 48].copy_from_slice(&(s - 101).to_le_bytes());
        std::fs::write(&sealed, d).unwrap();
        let need = image::inspect(&sealed).unwrap().stick_need;
        let mut held = disk.clone();
        held.size = need - 4096;
        let e = check(&job(sealed.clone(), held.clone())).unwrap_err();
        assert_eq!(e.code, FailCode::TooSmall);
        assert!(e.message.contains("too small for Zirah") && e.message.contains("stick of 2 GB or more"), "{}", e.message);
        assert!(e.detail.as_deref().unwrap_or("").contains("1.1 GB there for your files"));
        held.size = need;
        assert!(check(&job(sealed, held.clone())).is_ok());

        // A Zirah .iso (/usr last, at its real size): its system grows to a
        // 4 GiB slot, so it needs an 8 GB stick, and says why.
        let iso = dir.join("zirah_0.9.12_x86-64.iso");
        std::fs::write(&iso, crate::image::tests_support::tiny_zirah_iso(8192, 512)).unwrap();
        let need = image::inspect(&iso).unwrap().stick_need;
        held.size = need - 4096;
        let e = check(&job(iso.clone(), held.clone())).unwrap_err();
        assert!(e.message.contains("stick of 8 GB or more"), "{}", e.message);
        let detail = e.detail.unwrap_or_default();
        assert!(detail.contains("it takes 4.3 GB for its system") && detail.contains("1.1 GB for your files"), "{detail}");
        held.size = need;
        assert!(check(&job(iso, held)).is_ok());
        assert_eq!(stick_size_for(7_440_000_000), "8 GB");
        assert_eq!(stick_size_for(7_440_000_001), "16 GB");

        // Too large unless allowed.
        let mut big = disk.clone();
        big.size = 2_000_000_000_000;
        assert_eq!(check(&job(img.clone(), big.clone())).unwrap_err().code, FailCode::TooLarge);
        let mut j = job(img.clone(), big);
        j.allow_large = true;
        assert!(check(&j).is_ok());

        // A different stick at the same place.
        let mut other = disk.clone();
        other.fingerprint = "file:somewhere-else".into();
        assert_eq!(run(&job(img.clone(), other), &cancel, &mut |_| {}).unwrap_err().code, FailCode::Changed);

        // An incomplete image is refused before anything is opened.
        let short = dir.join("short.raw");
        std::fs::write(&short, &data[..data.len() / 2]).unwrap();
        assert_eq!(run(&job(short, disk.clone()), &cancel, &mut |_| {}).unwrap_err().code, FailCode::ImageIncomplete);

        // Stopping.
        cancel.store(true, Ordering::SeqCst);
        assert_eq!(run(&job(img.clone(), disk.clone()), &cancel, &mut |_| {}).unwrap_err().code, FailCode::Cancelled);

        std::env::remove_var("ZIRAH_USB_TEST_TARGET");
        std::fs::remove_dir_all(&dir).ok();
    }
}
