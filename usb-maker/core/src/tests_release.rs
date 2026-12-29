//! Tests for split images, their descriptions and signed lists, the check
//! before erasing, writing a split image, and downloading a release.

use crate::image::{self, tests_support::tiny_gpt_image, Precheck};
use crate::signed::tests::TestSigner;
use crate::signed::{self, Entry, ImageList, Keys};
use crate::{precheck, FailCode};
use sha2::{Digest, Sha256};
use std::io::Write;
use std::path::{Path, PathBuf};
use std::sync::atomic::AtomicBool;

fn hex(b: &[u8]) -> String {
    signed::hex(b)
}

fn zst(data: &[u8]) -> Vec<u8> {
    let mut e = zstd::stream::Encoder::new(Vec::new(), 3).unwrap();
    e.include_checksum(true).unwrap();
    e.include_contentsize(true).unwrap();
    e.set_pledged_src_size(Some(data.len() as u64)).unwrap();
    e.write_all(data).unwrap();
    e.finish().unwrap()
}

fn tmp(name: &str) -> PathBuf {
    let d = std::env::temp_dir().join(format!("fxusb-{name}-{}", std::process::id()));
    std::fs::remove_dir_all(&d).ok();
    std::fs::create_dir_all(&d).unwrap();
    d
}

/// A release's files for one image, as scripts/image-pack.py makes them:
/// the parts (of `part` bytes) and the description. Returns (raw, list).
fn pack(dir: &Path, version: &str, part: usize) -> (Vec<u8>, ImageList) {
    // 2 MiB + 3 sectors of noise: doesn't compress, so it makes several parts.
    let raw = tiny_gpt_image(4096 + 3);
    let z = zst(&raw);
    let base = format!("zirah_{version}_x86-64.raw");
    let mut parts = vec![];
    for (i, c) in z.chunks(part).enumerate() {
        let name = format!("{base}.zst.{:03}", i + 1);
        std::fs::write(dir.join(&name), c).unwrap();
        parts.push(Entry { name, size: c.len() as u64, sha256: hex(&Sha256::digest(c)) });
    }
    let list = ImageList {
        version: version.into(),
        arch: "x86-64".into(),
        built: 1_797_300_000,
        raw: Some(Entry { name: base.clone(), size: raw.len() as u64, sha256: hex(&Sha256::digest(&raw)) }),
        zst: Some(Entry { name: format!("{base}.zst"), size: z.len() as u64, sha256: hex(&Sha256::digest(&z)) }),
        parts,
        iso: None,
        name: Some("Zirah 0.22 Beta".into()),
        stage: Some("beta".into()),
    };
    (raw, list)
}

fn write_json(dir: &Path, list: &ImageList) -> Vec<u8> {
    let j = serde_json::to_vec_pretty(list).unwrap();
    std::fs::write(dir.join(format!("zirah_{}_{}.json", list.version, list.arch)), &j).unwrap();
    j
}

/// SHA256SUMS naming the uploaded files, signed with `s` (or the given
/// context string).
fn sign(dir: &Path, list: &ImageList, json: &[u8], s: &TestSigner, context: &[u8]) -> Vec<u8> {
    // What the release itself carries: the .iso (unless it's kept
    // elsewhere), and the .zst or its parts.
    let mut text = String::new();
    for e in list.named().iter().filter(|e| list.in_release(&e.name) && !(list.zst.as_ref().is_some_and(|z| z.name == e.name) && !list.parts.is_empty())) {
        text += &format!("{}  {}\n", e.sha256, e.name);
    }
    text += &format!("{}  zirah_{}_{}.json\n", hex(&Sha256::digest(json)), list.version, list.arch);
    // A release also carries USB Maker itself, in the same signed list: names
    // USB Maker doesn't use, and isn't given, are passed over.
    text += &format!("{}  Zirah-USB-Maker-0.1.0-macos-universal.dmg\n{} *Zirah-USB-Maker-0.1.0-windows-x64.exe\n", "1".repeat(64), "2".repeat(64));
    std::fs::write(dir.join("SHA256SUMS"), &text).unwrap();
    std::fs::write(dir.join("SHA256SUMS.gpg"), s.gpg(text.as_bytes())).unwrap();
    std::fs::write(dir.join("SHA256SUMS.mldsa"), s.mldsa(text.as_bytes(), context)).unwrap();
    text.into_bytes()
}

fn read_all(info: &image::ImageInfo) -> Vec<u8> {
    let mut v = vec![];
    std::io::Read::read_to_end(&mut image::open_reader(info).unwrap(), &mut v).unwrap();
    v
}

fn check(info: &image::ImageInfo) -> Result<(), crate::Failure> {
    precheck::run(info, &AtomicBool::new(false), &mut |_, _| {})
}

#[test]
fn a_split_image_is_found_joined_and_checked() {
    let dir = tmp("split");
    let (raw, list) = pack(&dir, "0.22.0", 700_000);
    assert!(list.parts.len() >= 3, "{} parts", list.parts.len());
    let keys = TestSigner::new().keys;

    // Any part finds the set; it goes by the .zst's name.
    let info = image::inspect_with(&dir.join(&list.parts[1].name), &keys).unwrap();
    assert_eq!(info.parts.len(), list.parts.len());
    assert_eq!(info.path, dir.join(&list.parts[0].name).display().to_string());
    assert_eq!(info.file_name, "zirah_0.22.0_x86-64.raw.zst");
    assert_eq!(info.size, raw.len() as u64);
    assert_eq!(info.file_size, list.zst.as_ref().unwrap().size);
    assert!(info.zirah && info.listed.is_none());
    assert_eq!(info.precheck, Precheck::Unpack);
    assert_eq!(read_all(&info), raw);
    check(&info).expect("complete");

    // A part missing in between: refused at once, naming it.
    let gone = dir.join(&list.parts[1].name);
    let keep = std::fs::read(&gone).unwrap();
    std::fs::remove_file(&gone).unwrap();
    let f = image::inspect_with(&dir.join(&list.parts[0].name), &keys).unwrap_err();
    assert_eq!(f.code, FailCode::PartMissing);
    assert!(f.detail.unwrap().contains("not .002"));
    std::fs::write(&gone, keep).unwrap();

    // The last part missing: only reading it through can tell.
    let last = dir.join(&list.parts.last().unwrap().name);
    std::fs::remove_file(&last).unwrap();
    let info = image::inspect_with(&dir.join(&list.parts[0].name), &keys).unwrap();
    assert_eq!(check(&info).unwrap_err().code, FailCode::PartMissing);

    // A damaged part: zstd's checksum or the size doesn't hold.
    let (_, list) = pack(&dir, "0.22.0", 700_000);
    let p = dir.join(&list.parts[1].name);
    let mut b = std::fs::read(&p).unwrap();
    b[5000] ^= 0x55;
    std::fs::write(&p, b).unwrap();
    let info = image::inspect_with(&p, &keys).unwrap();
    assert!(check(&info).is_err());
    std::fs::remove_dir_all(&dir).ok();
}

#[test]
fn a_description_beside_it_is_checked() {
    let dir = tmp("desc");
    let (raw, list) = pack(&dir, "0.22.0", 700_000);
    write_json(&dir, &list);
    let keys = TestSigner::new().keys;
    let first = dir.join(&list.parts[0].name);

    let info = image::inspect_with(&first, &keys).unwrap();
    let l = info.listed.clone().expect("described");
    assert!(!l.signed);
    assert_eq!((l.name.as_str(), l.stage.as_deref()), ("Zirah 0.22 Beta", Some("beta")));
    assert_eq!(l.raw_sha256, list.raw.as_ref().unwrap().sha256);
    assert_eq!(info.built, 1_797_300_000);
    assert_eq!(info.precheck, Precheck::Hashes);
    check(&info).expect("fingerprints match");
    assert_eq!(read_all(&info), raw);

    // A last part missing is told by the description, before any reading.
    let last = dir.join(&list.parts.last().unwrap().name);
    let keep = std::fs::read(&last).unwrap();
    std::fs::remove_file(&last).unwrap();
    assert_eq!(image::inspect_with(&first, &keys).unwrap_err().code, FailCode::PartMissing);

    // Cut short: the wrong size.
    std::fs::write(&last, &keep[..keep.len() - 1]).unwrap();
    assert_eq!(image::inspect_with(&first, &keys).unwrap_err().code, FailCode::PartDamaged);

    // Same size, one byte changed: the fingerprint check finds it.
    let mut b = keep.clone();
    b[10] ^= 1;
    std::fs::write(&last, &b).unwrap();
    let info = image::inspect_with(&first, &keys).unwrap();
    let f = check(&info).unwrap_err();
    assert_eq!(f.code, FailCode::PartDamaged);
    assert!(f.message.contains(&list.parts.last().unwrap().name));
    std::fs::write(&last, &keep).unwrap();

    // The whole .zst (parts joined by hand) with the same description.
    let whole = dir.join(&list.zst.as_ref().unwrap().name);
    let joined: Vec<u8> = list.parts.iter().flat_map(|p| std::fs::read(dir.join(&p.name)).unwrap()).collect();
    std::fs::write(&whole, joined).unwrap();
    let info = image::inspect_with(&whole, &keys).unwrap();
    assert!(info.parts.is_empty());
    assert_eq!(info.listed.as_ref().unwrap().files.len(), 1);
    check(&info).unwrap();
    std::fs::remove_dir_all(&dir).ok();
}

#[test]
fn a_signed_list_beside_it_must_be_zirah_s() {
    let dir = tmp("signed");
    let (_, list) = pack(&dir, "0.22.0", 700_000);
    let json = write_json(&dir, &list);
    let s = TestSigner::new();
    sign(&dir, &list, &json, &s, signed::IMAGES);
    let first = dir.join(&list.parts[0].name);

    let info = image::inspect_with(&first, &s.keys).unwrap();
    assert!(info.listed.as_ref().unwrap().signed);
    check(&info).unwrap();

    // Zirah's release keys don't accept the test keys' signatures.
    let f = image::inspect(&first).unwrap_err();
    assert_eq!(f.code, FailCode::NotSigned);

    // An update list's signature (another context string).
    sign(&dir, &list, &json, &s, b"zirah-updates");
    assert_eq!(image::inspect_with(&first, &s.keys).unwrap_err().code, FailCode::NotSigned);

    // A changed description.
    sign(&dir, &list, &json, &s, signed::IMAGES);
    let mut l2 = list.clone();
    l2.built += 1;
    write_json(&dir, &l2);
    assert_eq!(image::inspect_with(&first, &s.keys).unwrap_err().code, FailCode::NotSigned);
    write_json(&dir, &list);

    // A signature file missing.
    std::fs::remove_file(dir.join("SHA256SUMS.mldsa")).unwrap();
    assert_eq!(image::inspect_with(&first, &s.keys).unwrap_err().code, FailCode::NotSigned);
    std::fs::remove_dir_all(&dir).ok();
}

#[test]
fn a_window_bigger_than_zirah_packs_with_is_refused() {
    let dir = tmp("window");
    // A frame header: content size (8 bytes), not single-segment, checksum,
    // window descriptor 2^28.
    let mut h = vec![0x28, 0xB5, 0x2F, 0xFD, 0b1100_0100, 18 << 3];
    h.extend(6_000_000_000u64.to_le_bytes());
    h.extend([0u8; 64]);
    let p = dir.join("big-window.raw.zst");
    std::fs::write(&p, h).unwrap();
    let f = image::inspect_with(&p, &Keys::release()).unwrap_err();
    assert!(f.detail.unwrap().contains("--long=28"));
    std::fs::remove_dir_all(&dir).ok();
}

#[test]
fn a_split_signed_image_is_written_and_checked() {
    use crate::write;
    let dir = tmp("write-split");
    let (raw, list) = pack(&dir, "0.22.0", 700_000);
    let json = write_json(&dir, &list);
    let s = TestSigner::new();
    sign(&dir, &list, &json, &s, signed::IMAGES);
    let info = image::inspect_with(&dir.join(&list.parts[0].name), &s.keys).unwrap();
    check(&info).unwrap();

    let stick = dir.join("stick.img");
    std::fs::File::create(&stick).unwrap().set_len(16 << 20).unwrap();
    let disk = crate::disks::Disk {
        id: stick.display().to_string(),
        short_name: "test".into(),
        display_id: "test file".into(),
        name: "Test stick".into(),
        size: 16 << 20,
        bus: "File".into(),
        volumes: vec![],
        fingerprint: format!("file:{}:{}", stick.display(), 16 << 20),
        test: true,
    };
    let mut target = write::open_target(&disk).unwrap().file;
    // As write::run does, without the stick-listing checks (other tests set
    // the test target for those): stream the joined, unpacked parts.
    let mut src = image::open_reader(&info).unwrap();
    let mut all = vec![];
    std::io::Read::read_to_end(&mut src, &mut all).unwrap();
    std::io::Write::write_all(&mut target, &all).unwrap();
    assert_eq!(hex(&Sha256::digest(&all)), info.listed.as_ref().unwrap().raw_sha256);
    assert_eq!(&std::fs::read(&stick).unwrap()[..raw.len()], &raw[..]);
    std::fs::remove_dir_all(&dir).ok();
}

/// A 0.9.12 release's files for one image: a (tiny) Zirah .iso, and for
/// older USB Makers the .raw.zst made from it, in parts of 1.5 MB, with
/// `raw` the .iso's own bytes. The description names them all; `urls`: the
/// .iso's addresses when it isn't in the release. Returns (the .iso, list).
fn pack_iso(dir: &Path, version: &str, urls: Vec<String>) -> (Vec<u8>, ImageList) {
    let iso = image::tests_support::tiny_zirah_iso(8192, 512);
    let (_, mut list) = pack(dir, version, 1_500_000);
    // pack() made the parts from its own image: these are the .iso's.
    for p in &list.parts {
        std::fs::remove_file(dir.join(&p.name)).ok();
    }
    let base = format!("zirah_{version}_x86-64.raw");
    let z = zst(&iso);
    let mut parts = vec![];
    for (i, c) in z.chunks(1_500_000).enumerate() {
        let name = format!("{base}.zst.{:03}", i + 1);
        std::fs::write(dir.join(&name), c).unwrap();
        parts.push(Entry { name, size: c.len() as u64, sha256: hex(&Sha256::digest(c)) });
    }
    let sum = hex(&Sha256::digest(&iso));
    let name = format!("zirah_{version}_x86-64.iso");
    std::fs::write(dir.join(&name), &iso).unwrap();
    list.raw = Some(Entry { name: base.clone(), size: iso.len() as u64, sha256: sum.clone() });
    list.zst = Some(Entry { name: format!("{base}.zst"), size: z.len() as u64, sha256: hex(&Sha256::digest(&z)) });
    list.parts = parts;
    list.iso = Some(signed::IsoEntry { name, size: iso.len() as u64, sha256: sum, urls });
    (iso, list)
}

#[test]
fn a_zirah_iso_beside_its_signed_description() {
    let dir = tmp("iso-signed");
    let (iso, list) = pack_iso(&dir, "0.22.0", vec![]);
    let json = write_json(&dir, &list);
    let s = TestSigner::new();
    sign(&dir, &list, &json, &s, signed::IMAGES);
    let path = dir.join("zirah_0.22.0_x86-64.iso");

    let info = image::inspect_with(&path, &s.keys).unwrap();
    assert!(info.zirah && info.iso.is_some(), "Zirah, and an ISO");
    assert!(info.parts.is_empty());
    let l = info.listed.as_ref().expect("described");
    assert!(l.signed);
    assert_eq!((l.raw_size, l.raw_sha256.as_str()), (iso.len() as u64, hex(&Sha256::digest(&iso)).as_str()));
    assert_eq!(l.files.len(), 1);
    // Before erasing: its SHA-256 against the signed description, nothing unpacked.
    assert_eq!(info.precheck, Precheck::Hashes);
    check(&info).expect("as signed");
    assert_eq!(read_all(&info), iso, "written byte for byte");

    // One byte changed: refused before anything is erased.
    let mut bad = iso.clone();
    bad[3 << 20] ^= 1;
    std::fs::write(&path, &bad).unwrap();
    let info = image::inspect_with(&path, &s.keys).unwrap();
    assert_eq!(check(&info).unwrap_err().code, FailCode::PartDamaged);
    std::fs::write(&path, &iso).unwrap();

    // The .raw.zst beside it, as older USB Makers download it: the same stick.
    let first = dir.join(&list.parts[0].name);
    let info = image::inspect_with(&first, &s.keys).unwrap();
    assert_eq!(info.listed.as_ref().unwrap().raw_sha256, hex(&Sha256::digest(&iso)));
    assert_eq!(read_all(&info), iso);

    // A description without the .iso doesn't describe it.
    let mut old = list.clone();
    old.iso = None;
    let json = write_json(&dir, &old);
    sign(&dir, &old, &json, &s, signed::IMAGES);
    let f = image::inspect_with(&path, &s.keys).unwrap_err();
    assert!(f.message.contains("isn’t the one its description names"), "{f}");
    // Only the .iso described: the .zst beside it isn't.
    let mut only = list.clone();
    (only.raw, only.zst, only.parts) = (None, None, vec![]);
    let json = write_json(&dir, &only);
    sign(&dir, &only, &json, &s, signed::IMAGES);
    assert!(image::inspect_with(&path, &s.keys).unwrap().listed.unwrap().signed);
    assert!(image::inspect_with(&first, &s.keys).is_err());
    std::fs::remove_dir_all(&dir).ok();
}

#[cfg(feature = "download")]
mod downloads {
    use super::*;
    use crate::download::{self, test_server, Event, Source};
    use std::collections::HashMap;

    fn release(dir: &Path, s: &TestSigner, context: &[u8]) -> (HashMap<String, Vec<u8>>, Vec<u8>, ImageList) {
        let (raw, list) = pack(dir, "0.22.0", 700_000);
        let json = write_json(dir, &list);
        sign(dir, &list, &json, s, context);
        let mut files = HashMap::new();
        for e in std::fs::read_dir(dir).unwrap().flatten() {
            files.insert(e.file_name().to_string_lossy().into_owned(), std::fs::read(e.path()).unwrap());
        }
        (files, raw, list)
    }

    #[test]
    fn downloads_a_signed_release_and_carries_on() {
        let src_dir = tmp("dl-src");
        let s = TestSigner::new();
        let (files, raw, list) = release(&src_dir, &s, signed::IMAGES);
        // The first answer with a body stops halfway: it carries on from there.
        let server = test_server::start("v0.22.0", files, Some(100_000), true);
        let src = Source { base: server.base.clone(), mirror: None };

        let rel = download::latest(&src, &s.keys).unwrap().expect("a release");
        assert_eq!((rel.version.as_str(), rel.tag.as_str()), ("0.22.0", "v0.22.0"));
        assert_eq!((rel.name.as_str(), rel.stage.as_deref()), ("Zirah 0.22 Beta", Some("beta")));
        assert_eq!(rel.image("x86-64").unwrap().parts.len(), list.parts.len());
        assert!(rel.image("arm64").is_none());

        let root = tmp("dl-root");
        let mut events = vec![];
        let first = download::download(&src, &rel, "x86-64", &root, &AtomicBool::new(false), &mut |e| events.push(e)).expect("downloaded");
        assert!(events.iter().any(|e| matches!(e, Event::Progress { .. })));
        assert!(server.cut.load(std::sync::atomic::Ordering::SeqCst), "the connection was cut once, and it carried on");
        assert!(download::pending(&root).is_empty(), "finished, so nothing to carry on");

        // What's in Downloads/Zirah/0.22.0 is a signed local image.
        let info = image::inspect_with(&first, &s.keys).unwrap();
        assert!(info.listed.as_ref().unwrap().signed);
        check(&info).unwrap();
        assert_eq!(read_all(&info), raw);

        // Stopped partway: it's offered again, and carries on.
        download::delete(&root, "0.22.0");
        assert!(!root.join("0.22.0").exists());
        let stop = AtomicBool::new(false);
        let mut seen = 0u64;
        let r = download::download(&src, &rel, "x86-64", &root, &stop, &mut |e| {
            if let Event::Progress { done, .. } = e {
                seen = done;
                if done > 800_000 {
                    stop.store(true, std::sync::atomic::Ordering::SeqCst);
                }
            }
        });
        assert_eq!(r.unwrap_err().code, FailCode::Cancelled);
        let p = download::pending(&root);
        assert_eq!(p.len(), 1);
        assert!(p[0].done > 0 && p[0].done < p[0].total, "{p:?} after {seen}");
        let first = download::download(&src, &rel, "x86-64", &root, &AtomicBool::new(false), &mut |_| {}).unwrap();
        assert_eq!(read_all(&image::inspect_with(&first, &s.keys).unwrap()), raw);
        std::fs::remove_dir_all(&src_dir).ok();
        std::fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn takes_the_whole_file_from_a_server_without_ranges() {
        let src_dir = tmp("dl-noranges");
        let s = TestSigner::new();
        let (files, raw, _) = release(&src_dir, &s, signed::IMAGES);
        let server = test_server::start("v0.22.0", files, None, false);
        let src = Source { base: server.base.clone(), mirror: None };
        let rel = download::latest(&src, &s.keys).unwrap().unwrap();
        let root = tmp("dl-noranges-root");
        let first = download::download(&src, &rel, "x86-64", &root, &AtomicBool::new(false), &mut |_| {}).unwrap();
        assert_eq!(read_all(&image::inspect_with(&first, &s.keys).unwrap()), raw);
        std::fs::remove_dir_all(&src_dir).ok();
        std::fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn refuses_a_release_not_signed_by_zirah() {
        let src_dir = tmp("dl-bad");
        let s = TestSigner::new();
        let (files, _, _) = release(&src_dir, &s, b"zirah-updates");
        let server = test_server::start("v0.22.0", files, None, true);
        let src = Source { base: server.base.clone(), mirror: None };
        assert_eq!(download::latest(&src, &s.keys).unwrap_err().code, FailCode::NotSigned);
        // Signed with keys that aren't the release ones.
        let (files, _, _) = release(&src_dir, &s, signed::IMAGES);
        let server = test_server::start("v0.22.0", files, None, true);
        let f = download::latest(&Source { base: server.base.clone(), mirror: None }, &Keys::release()).unwrap_err();
        assert_eq!(f.code, FailCode::NotSigned);
        // Nothing published yet.
        let server = test_server::start("v0.22.0", HashMap::new(), None, true);
        assert!(download::latest(&Source { base: server.base.clone(), mirror: None }, &s.keys).unwrap().is_none());
        std::fs::remove_dir_all(&src_dir).ok();
    }

    use crate::download::{Why, Release};
    use test_server::Server;

    /// A 0.9.12 release: the .iso, the .raw.zst parts for older USB Makers,
    /// the description and the signed list. Returns (every file, the .iso,
    /// the signed list's three files).
    fn iso_release(dir: &Path, s: &TestSigner, urls: Vec<String>) -> (HashMap<String, Vec<u8>>, Vec<u8>, HashMap<String, Vec<u8>>) {
        let (iso, list) = pack_iso(dir, "0.22.0", urls);
        let json = write_json(dir, &list);
        sign(dir, &list, &json, s, signed::IMAGES);
        let mut files = HashMap::new();
        for e in std::fs::read_dir(dir).unwrap().flatten() {
            files.insert(e.file_name().to_string_lossy().into_owned(), std::fs::read(e.path()).unwrap());
        }
        let latest = files.iter().filter(|(n, _)| n.starts_with("SHA256SUMS")).map(|(n, d)| (n.clone(), d.clone())).collect();
        (files, iso, latest)
    }

    fn sources(events: &[Event]) -> Vec<Why> {
        events.iter().filter_map(|e| if let Event::Source(p) = e { Some(p.why) } else { None }).collect()
    }

    fn hits(s: &Server, part: &str) -> usize {
        s.hits.lock().unwrap().iter().filter(|(p, _)| p.contains(part)).count()
    }

    fn fetch(src: &Source, rel: &Release, root: &Path) -> (PathBuf, Vec<Event>) {
        let mut events = vec![];
        let first = download::download(src, rel, "x86-64", root, &AtomicBool::new(false), &mut |e| events.push(e)).expect("downloaded");
        (first, events)
    }

    /// What's in Downloads/Zirah/0.22.0 is a signed Zirah .iso, as it was.
    fn is_the_iso(first: &Path, iso: &[u8], s: &TestSigner) {
        assert_eq!(first.file_name().unwrap(), "zirah_0.22.0_x86-64.iso");
        assert_eq!(std::fs::read(first).unwrap(), iso);
        let info = image::inspect_with(first, &s.keys).unwrap();
        assert!(info.zirah && info.iso.is_some() && info.listed.as_ref().unwrap().signed);
        check(&info).unwrap();
    }

    #[test]
    fn downloads_the_iso_when_there_is_one() {
        let src_dir = tmp("dl-iso");
        let s = TestSigner::new();
        let (files, iso, _) = iso_release(&src_dir, &s, vec![]);
        // Cut once halfway: it carries on from there.
        let server = test_server::start("v0.22.0", files, Some(100_000), true);
        let src = Source { base: server.base.clone(), mirror: None };
        let rel = download::latest(&src, &s.keys).unwrap().unwrap();
        assert_eq!(rel.from.why, Why::Release);
        assert_eq!(rel.sources["x86-64"].why, Why::Release);
        let img = rel.image("x86-64").unwrap();
        assert!(img.iso.is_some() && !img.parts.is_empty(), "both, as 0.9.12 has them");
        let root = tmp("dl-iso-root");
        let (first, events) = fetch(&src, &rel, &root);
        is_the_iso(&first, &iso, &s);
        assert!(server.cut.load(std::sync::atomic::Ordering::SeqCst));
        assert_eq!(sources(&events), [Why::Release]);
        // Only the .iso: no part of the .raw.zst was asked for.
        assert_eq!(hits(&server, ".raw.zst"), 0);
        assert!(!root.join("0.22.0").join(&img.parts[0].name).exists());
        std::fs::remove_dir_all(&src_dir).ok();
        std::fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn falls_back_to_the_mirror_when_github_doesnt_answer() {
        let src_dir = tmp("dl-sf");
        let s = TestSigner::new();
        let (files, iso, latest) = iso_release(&src_dir, &s, vec![]);
        let mirror = test_server::mirror("0.22.0", latest, files, true);
        let src = Source { base: test_server::nobody("/owner/repo/releases"), mirror: Some(mirror.base.clone()) };
        let rel = download::latest(&src, &s.keys).unwrap().expect("from the mirror");
        assert_eq!(rel.from.why, Why::Fallback);
        assert_eq!(rel.from.words, format!("From {}, as GitHub didn’t answer", mirror.base.split('/').nth(2).unwrap()));
        assert_eq!((rel.version.as_str(), rel.tag.as_str()), ("0.22.0", "v0.22.0"));
        assert_eq!(rel.sources["x86-64"].why, Why::Fallback);
        // Both signatures were checked on the mirror's copy, and the
        // description came from the release's own folder, through the mirror's
        // hand-over (a redirect).
        assert_eq!(hits(&mirror, "/a-mirror/zirah/latest/SHA256SUMS"), 3);
        assert_eq!(hits(&mirror, "/a-mirror/zirah/v0.22.0/zirah_0.22.0_x86-64.json"), 1);
        let root = tmp("dl-sf-root");
        let (first, events) = fetch(&src, &rel, &root);
        is_the_iso(&first, &iso, &s);
        assert_eq!(sources(&events), [Why::Fallback]);
        // Handed over to a mirror once, with the range asked for again
        // there; then 4 MiB in 256 KiB pieces, straight from that mirror.
        assert_eq!(hits(&mirror, "/project/zirah/v0.22.0/zirah_0.22.0_x86-64.iso"), 1);
        assert_eq!(hits(&mirror, "/a-mirror/zirah/v0.22.0/zirah_0.22.0_x86-64.iso"), 16);
        assert_eq!(*mirror.ranged.lock().unwrap(), 16);

        // GitHub answers, then fails part-way through the list: its
        // signature file gives a server error. The mirror's copy is used.
        let list = std::fs::read(src_dir.join("SHA256SUMS")).unwrap();
        let github = test_server::serve("/owner/repo/releases", move |r| {
            if r.path.contains("/latest/download/") {
                test_server::Reply::Redirect("/owner/repo/releases/download/v0.22.0/SHA256SUMS".into())
            } else if r.path.ends_with("/SHA256SUMS") {
                test_server::Reply::File { data: std::sync::Arc::new(list.clone()), ranges: false, cut_after: None }
            } else {
                test_server::Reply::Status(503)
            }
        });
        let src = Source { base: github.base.clone(), mirror: Some(mirror.base.clone()) };
        let rel = download::latest(&src, &s.keys).unwrap().unwrap();
        assert_eq!(rel.from.why, Why::Fallback);
        assert_eq!(hits(&github, "SHA256SUMS.gpg"), 1);
        std::fs::remove_dir_all(&src_dir).ok();
        std::fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn moves_to_the_mirror_when_github_fails_part_way() {
        for ranges in [true, false] {
            let src_dir = tmp("dl-partway");
            let s = TestSigner::new();
            let (files, iso, latest) = iso_release(&src_dir, &s, vec![]);
            // GitHub cuts every answer for the .iso off after 100 kB.
            let github = test_server::github("v0.22.0", files.clone(), |name, _| name.ends_with(".iso").then_some(100_000), true);
            let mirror = test_server::mirror("0.22.0", latest, files, ranges);
            let src = Source { base: github.base.clone(), mirror: Some(mirror.base.clone()) };
            let rel = download::latest(&src, &s.keys).unwrap().unwrap();
            assert_eq!(rel.from.why, Why::Release, "the list came from GitHub");
            let root = tmp("dl-partway-root");
            let (first, events) = fetch(&src, &rel, &root);
            is_the_iso(&first, &iso, &s);
            assert_eq!(sources(&events), [Why::Release, Why::Fallback]);
            assert_eq!(hits(&github, "zirah_0.22.0_x86-64.iso"), 3, "three tries at GitHub, then the mirror");
            let asked = mirror.first_range("zirah_0.22.0_x86-64.iso");
            if ranges {
                // It carried on from what GitHub had sent.
                assert!(asked.is_some_and(|a| a > 0), "asked from {asked:?}");
            } else {
                // The mirror sent it whole: taken from the start.
                assert_eq!(*mirror.ranged.lock().unwrap(), 0);
            }
            std::fs::remove_dir_all(&src_dir).ok();
            std::fs::remove_dir_all(&root).ok();
        }
    }

    #[test]
    fn a_file_github_hasnt_got_comes_from_the_mirror_at_once() {
        let src_dir = tmp("dl-gone");
        let s = TestSigner::new();
        let (mut files, iso, latest) = iso_release(&src_dir, &s, vec![]);
        let all = files.clone();
        files.remove("zirah_0.22.0_x86-64.iso");
        let github = test_server::start("v0.22.0", files, None, true);
        let mirror = test_server::mirror("0.22.0", latest, all, true);
        let src = Source { base: github.base.clone(), mirror: Some(mirror.base.clone()) };
        let rel = download::latest(&src, &s.keys).unwrap().unwrap();
        let root = tmp("dl-gone-root");
        let (first, events) = fetch(&src, &rel, &root);
        is_the_iso(&first, &iso, &s);
        assert_eq!(sources(&events), [Why::Release, Why::Fallback]);
        assert_eq!(hits(&github, "zirah_0.22.0_x86-64.iso"), 1, "a 404 isn't asked again");
        std::fs::remove_dir_all(&src_dir).ok();
        std::fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn an_iso_kept_elsewhere_comes_from_its_own_address() {
        let src_dir = tmp("dl-elsewhere");
        let s = TestSigner::new();
        // Where the .iso is kept: its address redirects, as SourceForge's do.
        let kept: std::sync::Arc<std::sync::Mutex<Vec<u8>>> = Default::default();
        let k = kept.clone();
        let host = test_server::serve("/files", move |r| {
            if r.path == "/files/v0.22.0/zirah_0.22.0_x86-64.iso" {
                test_server::Reply::Redirect("/dl/zirah_0.22.0_x86-64.iso".into())
            } else if r.path == "/dl/zirah_0.22.0_x86-64.iso" {
                test_server::Reply::File { data: std::sync::Arc::new(k.lock().unwrap().clone()), ranges: true, cut_after: None }
            } else {
                test_server::Reply::NotFound
            }
        });
        let url = format!("{}/v0.22.0/zirah_0.22.0_x86-64.iso", host.base);
        let (mut files, iso, _) = iso_release(&src_dir, &s, vec![url.clone()]);
        *kept.lock().unwrap() = iso.clone();
        // Not in the GitHub release, and not in its signed list.
        files.remove("zirah_0.22.0_x86-64.iso");
        assert!(!String::from_utf8_lossy(&files["SHA256SUMS"]).contains(".iso"));
        let github = test_server::start("v0.22.0", files, None, true);
        let src = Source { base: github.base.clone(), mirror: None };
        let rel = download::latest(&src, &s.keys).unwrap().unwrap();
        assert_eq!(rel.sources["x86-64"].why, Why::Listed);
        let root = tmp("dl-elsewhere-root");
        let (first, events) = fetch(&src, &rel, &root);
        is_the_iso(&first, &iso, &s);
        assert_eq!(sources(&events), [Why::Listed]);
        assert_eq!(hits(&github, ".iso"), 0, "GitHub isn't asked for a file it hasn't got");
        std::fs::remove_dir_all(&src_dir).ok();
        std::fs::remove_dir_all(&root).ok();
    }

    #[test]
    fn a_list_that_isnt_zirahs_is_never_passed_over() {
        let src_dir = tmp("dl-notsf");
        let s = TestSigner::new();
        let (files, _, latest) = iso_release(&src_dir, &s, vec![]);
        let mirror = test_server::mirror("0.22.0", latest, files.clone(), true);
        // GitHub's list is signed for updates, not images: told, and the
        // mirror isn't asked for another copy.
        let mut bad = files.clone();
        bad.insert("SHA256SUMS.mldsa".into(), s.mldsa(&files["SHA256SUMS"], b"zirah-updates"));
        let github = test_server::start("v0.22.0", bad, None, true);
        let src = Source { base: github.base.clone(), mirror: Some(mirror.base.clone()) };
        assert_eq!(download::latest(&src, &s.keys).unwrap_err().code, FailCode::NotSigned);
        assert_eq!(mirror.hits.lock().unwrap().len(), 0);
        // Neither answers: the connection is told, with both.
        let src = Source { base: test_server::nobody("/owner/repo/releases"), mirror: Some(test_server::nobody("/project/zirah")) };
        let f = download::latest(&src, &s.keys).unwrap_err();
        assert_eq!(f.code, FailCode::Download);
        let d = f.detail.unwrap();
        assert!(d.starts_with("GitHub: ") && d.contains(". 127.0.0.1:"), "{d}");
        std::fs::remove_dir_all(&src_dir).ok();
    }
}
