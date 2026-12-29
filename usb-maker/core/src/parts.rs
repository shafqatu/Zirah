//! Images that come in parts, and the list of files that may sit beside an
//! image.
//!
//! A Zirah release carries its stick image packed with zstd, and split into
//! numbered parts when that is still bigger than a release file may be
//! (`zirah_<version>_<arch>.raw.zst.001`, `.002`, …). Choosing any part
//! finds the others beside it. They are read one after another as one stream,
//! so nothing is joined on disk.
//!
//! Beside them may be the release's description of the image
//! (`zirah_<version>_<arch>.json`: every part's size and SHA-256, and the
//! unpacked image's) and its signed list (`SHA256SUMS` with `.gpg` and
//! `.mldsa`). When the list is there, both signatures must be Zirah's and
//! the description must be the listed one, or the image is refused. Without a
//! signed list, a description is still used for sizes and fingerprints, just
//! not called signed.

use crate::image::read_full;
use crate::signed::{self, ImageList, Keys};
use crate::{FailCode, Failure};
use serde::{Deserialize, Serialize};
use sha2::{Digest, Sha256};
use std::fs::File;
use std::io::{self, Read};
use std::path::{Path, PathBuf};

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct PartFile {
    pub path: String,
    pub name: String,
    pub size: u64,
}

/// What the description beside an image says, once checked against the files.
#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct Listed {
    pub version: String,
    /// What the release calls itself ("Zirah 0.9 Beta"), or "Zirah <version>".
    pub name: String,
    /// "beta" or "rc"; none for a finished release.
    pub stage: Option<String>,
    pub arch: String,
    pub built: u64,
    /// The description is named in a list carrying both of Zirah's
    /// signatures.
    pub signed: bool,
    /// The unpacked image's size and SHA-256: what the stick must hold.
    pub raw_size: u64,
    pub raw_sha256: String,
    /// The files read for the image, with the sizes and SHA-256 sums they
    /// must have.
    pub files: Vec<ListedFile>,
}

#[derive(Debug, Clone, Serialize, Deserialize, PartialEq)]
#[serde(rename_all = "camelCase")]
pub struct ListedFile {
    pub path: String,
    pub size: u64,
    pub sha256: String,
}

/// `name.zst.001` → ("name.zst", 1)
pub fn part_number(file_name: &str) -> Option<(&str, u32)> {
    let (base, n) = file_name.rsplit_once('.')?;
    if n.len() != 3 || !n.bytes().all(|c| c.is_ascii_digit()) || !base.ends_with(".zst") {
        return None;
    }
    let n: u32 = n.parse().ok()?;
    (n > 0).then_some((base, n))
}

fn missing(found: &[u32], gone: &[u32], base: &str, dir: &Path) -> Failure {
    let names = |v: &[u32]| v.iter().map(|n| format!(".{n:03}")).collect::<Vec<_>>().join(", ");
    Failure::new(FailCode::PartMissing, "A part of this image is missing")
        .detail(format!(
            "Found {base}{} in {}, but not {}. Put all the parts in one folder, then choose the first one again. Nothing was erased.",
            names(found),
            // The folder by its name: the whole path is in the window already.
            dir.file_name().map(|n| n.to_string_lossy().into_owned()).filter(|n| !n.is_empty()).unwrap_or_else(|| dir.display().to_string()),
            names(gone)
        ))
}

/// The parts of a split image, when `path` is one of them: every part from
/// .001 up, in order. Refused when one is missing in between.
pub fn find(path: &Path) -> Result<Option<Vec<PathBuf>>, Failure> {
    let name = match path.file_name().map(|n| n.to_string_lossy().into_owned()) {
        Some(n) => n,
        None => return Ok(None),
    };
    let base = match part_number(&name) {
        Some((base, _)) => base.to_string(),
        None => return Ok(None),
    };
    let dir = path.parent().unwrap_or(Path::new("."));
    let mut found: Vec<u32> = std::fs::read_dir(if dir.as_os_str().is_empty() { Path::new(".") } else { dir })
        .map_err(|e| Failure::new(FailCode::ImageUnreadable, "The image’s folder can’t be read.").detail(e.to_string()))?
        .filter_map(|e| e.ok())
        .filter(|e| e.path().is_file())
        .filter_map(|e| {
            let n = e.file_name().to_string_lossy().into_owned();
            part_number(&n).filter(|(b, _)| *b == base).map(|(_, k)| k)
        })
        .collect();
    found.sort_unstable();
    let last = *found.last().unwrap_or(&1);
    let gone: Vec<u32> = (1..=last).filter(|k| !found.contains(k)).collect();
    if !gone.is_empty() {
        return Err(missing(&found, &gone, &base, dir));
    }
    Ok(Some(found.iter().map(|k| dir.join(format!("{base}.{k:03}"))).collect()))
}

/// Reads the given files one after another, as one stream.
pub struct Joined {
    files: Vec<PathBuf>,
    next: usize,
    cur: Option<File>,
}

impl Joined {
    pub fn new(files: Vec<PathBuf>) -> Joined {
        Joined { files, next: 0, cur: None }
    }
}

impl Read for Joined {
    fn read(&mut self, buf: &mut [u8]) -> io::Result<usize> {
        loop {
            if self.cur.is_none() {
                match self.files.get(self.next) {
                    Some(p) => {
                        self.cur = Some(File::open(p)?);
                        self.next += 1;
                    }
                    None => return Ok(0),
                }
            }
            let n = self.cur.as_mut().unwrap().read(buf)?;
            if n > 0 || buf.is_empty() {
                return Ok(n);
            }
            self.cur = None;
        }
    }
}

pub(crate) fn sha256_file(path: &Path) -> io::Result<String> {
    let mut f = File::open(path)?;
    let mut h = Sha256::new();
    let mut buf = vec![0u8; 1 << 20];
    loop {
        let n = read_full(&mut f, &mut buf)?;
        if n == 0 {
            break;
        }
        h.update(&buf[..n]);
    }
    Ok(signed::hex(&h.finalize()))
}

fn not_signed(why: impl Into<String>) -> Failure {
    Failure::new(FailCode::NotSigned, "This image’s list of files isn’t signed by Zirah")
        .detail(format!("{}. None of it was used and nothing was erased. Someone may be handing out a copy that isn’t Zirah’s.", why.into()))
}

/// The description beside an image (`chosen`: the .iso, the .zst or its
/// parts), checked against them. None when there is no description beside it.
pub fn listing(chosen: &[PathBuf], keys: &Keys) -> Result<Option<Listed>, Failure> {
    let first = &chosen[0];
    let dir = first.parent().unwrap_or(Path::new("."));
    let name = first.file_name().map(|n| n.to_string_lossy().into_owned()).unwrap_or_default();
    let json_name = match ImageList::name_for(&name) {
        Some(n) => n,
        None => return Ok(None),
    };
    let json_path = dir.join(&json_name);
    let json = match std::fs::read(&json_path) {
        Ok(j) => j,
        Err(e) if e.kind() == io::ErrorKind::NotFound => return Ok(None),
        Err(e) => return Err(Failure::new(FailCode::ImageUnreadable, "The image’s description can’t be read.").detail(e.to_string())),
    };
    let list = ImageList::parse(&json).map_err(|e| Failure::new(FailCode::ImageUnreadable, "The image’s description can’t be read.").detail(e))?;

    // The signed list, when it's there: all three files, or it doesn't count.
    let sums = dir.join("SHA256SUMS");
    let mut signed = false;
    if sums.is_file() {
        let read = |p: PathBuf| std::fs::read(&p).map_err(|_| not_signed(format!("{} is missing", p.file_name().unwrap().to_string_lossy())));
        let text = read(sums.clone())?;
        let gpg = read(dir.join("SHA256SUMS.gpg"))?;
        let ml = read(dir.join("SHA256SUMS.mldsa"))?;
        signed::check(&text, &gpg, &ml, keys, signed::IMAGES).map_err(not_signed)?;
        let lines = signed::parse_sums(&String::from_utf8_lossy(&text)).map_err(not_signed)?;
        let json_sum = signed::hex(&Sha256::digest(&json));
        match lines.iter().find(|(n, _)| *n == json_name) {
            Some((_, s)) if *s == json_sum => {}
            Some(_) => return Err(not_signed(format!("{json_name} isn’t the one its signed list names"))),
            None => return Err(not_signed(format!("its signed list doesn’t name {json_name}"))),
        }
        for e in list.named() {
            if let Some((_, s)) = lines.iter().find(|(n, _)| *n == e.name) {
                if *s != e.sha256 {
                    return Err(not_signed(format!("{} has two different fingerprints in its lists", e.name)));
                }
            }
        }
        signed = true;
    }

    // The chosen files against the description: the .iso, or the .zst (whole
    // or in parts). What goes on the stick is the .iso itself, or the .zst
    // unpacked.
    let names: Vec<String> = chosen.iter().map(|p| p.file_name().unwrap().to_string_lossy().into_owned()).collect();
    let other = |describes: &str| {
        Failure::new(FailCode::ImageUnreadable, "This file isn’t the one its description names.").detail(format!("{json_name} describes {describes}"))
    };
    let described = list.iso.as_ref().map(|i| i.name.clone()).or(list.zst.as_ref().map(|z| z.name.clone())).unwrap_or_default();
    let (expect, raw): (Vec<signed::Entry>, signed::Entry) = if names.len() == 1 && names[0].ends_with(".iso") {
        match list.iso.as_ref().filter(|i| i.name == names[0]) {
            Some(i) => (vec![i.entry()], i.entry()),
            None => return Err(other(&described)),
        }
    } else {
        let (Some(zst), Some(raw)) = (list.zst.as_ref(), list.raw.as_ref()) else { return Err(other(&described)) };
        let expect = if names.len() == 1 && names[0] == zst.name { vec![zst.clone()] } else { list.parts.clone() };
        if expect.is_empty() || (names.len() == 1 && names[0] != zst.name && list.parts.is_empty()) {
            return Err(other(&zst.name));
        }
        let want: Vec<&str> = expect.iter().map(|e| e.name.as_str()).collect();
        if names.iter().map(String::as_str).collect::<Vec<_>>() != want {
            let have: Vec<u32> = names.iter().filter_map(|n| part_number(n).map(|(_, k)| k)).collect();
            let gone: Vec<u32> = want.iter().filter(|w| !names.iter().any(|n| n == *w)).filter_map(|w| part_number(w).map(|(_, k)| k)).collect();
            return Err(missing(&have, &gone, &zst.name, dir));
        }
        (expect, raw.clone())
    };
    let mut files = vec![];
    for (p, e) in chosen.iter().zip(&expect) {
        let size = std::fs::metadata(p).map(|m| m.len()).unwrap_or(0);
        if size != e.size {
            return Err(Failure::new(FailCode::PartDamaged, format!("{} isn’t complete", e.name))
                .detail(format!("It holds {size} bytes; its description says {}. Download it again. Nothing was erased.", e.size)));
        }
        files.push(ListedFile { path: p.display().to_string(), size, sha256: e.sha256.clone() });
    }
    let (name, stage) = signed::release_name(&list.version, list.name.as_deref(), list.stage.as_deref());
    Ok(Some(Listed {
        name,
        stage: stage.map(str::to_string),
        version: list.version,
        arch: list.arch,
        built: list.built,
        signed,
        raw_size: raw.size,
        raw_sha256: raw.sha256,
        files,
    }))
}

/// Checks each listed file's SHA-256, for the check before anything is erased.
pub fn check_files(listed: &Listed, cancel: &std::sync::atomic::AtomicBool, progress: &mut dyn FnMut(u64, u64)) -> Result<(), Failure> {
    let total: u64 = listed.files.iter().map(|f| f.size).sum();
    let mut done = 0u64;
    let mut buf = vec![0u8; 4 << 20];
    for f in &listed.files {
        let path = Path::new(&f.path);
        let name = path.file_name().unwrap_or_default().to_string_lossy().into_owned();
        let mut file = File::open(path).map_err(|e| Failure::new(FailCode::PartMissing, format!("{name} can’t be read")).detail(e.to_string()))?;
        let mut h = Sha256::new();
        loop {
            if cancel.load(std::sync::atomic::Ordering::SeqCst) {
                return Err(Failure::new(FailCode::Cancelled, "The check was stopped."));
            }
            let n = read_full(&mut file, &mut buf).map_err(|e| Failure::new(FailCode::PartDamaged, format!("{name} can’t be read")).detail(e.to_string()))?;
            if n == 0 {
                break;
            }
            h.update(&buf[..n]);
            done += n as u64;
            progress(done, total);
        }
        if signed::hex(&h.finalize()) != f.sha256 {
            return Err(Failure::new(FailCode::PartDamaged, format!("{name} is damaged"))
                .detail(format!("Its SHA-256 isn’t the one {}. Download it again. Nothing was erased.", if listed.signed { "Zirah signed" } else { "its description gives" })));
        }
    }
    Ok(())
}
