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
        raw: Entry { name: base.clone(), size: raw.len() as u64, sha256: hex(&Sha256::digest(&raw)) },
        zst: Entry { name: format!("{base}.zst"), size: z.len() as u64, sha256: hex(&Sha256::digest(&z)) },
        parts,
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
    let mut text = String::new();
    for e in list.files() {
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
    assert_eq!(info.file_size, list.zst.size);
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
    assert_eq!(l.raw_sha256, list.raw.sha256);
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
    let whole = dir.join(&list.zst.name);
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
        let src = Source { base: server.base.clone() };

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
        let src = Source { base: server.base.clone() };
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
        let src = Source { base: server.base.clone() };
        assert_eq!(download::latest(&src, &s.keys).unwrap_err().code, FailCode::NotSigned);
        // Signed with keys that aren't the release ones.
        let (files, _, _) = release(&src_dir, &s, signed::IMAGES);
        let server = test_server::start("v0.22.0", files, None, true);
        let f = download::latest(&Source { base: server.base.clone() }, &Keys::release()).unwrap_err();
        assert_eq!(f.code, FailCode::NotSigned);
        // Nothing published yet.
        let server = test_server::start("v0.22.0", HashMap::new(), None, true);
        assert!(download::latest(&Source { base: server.base.clone() }, &s.keys).unwrap().is_none());
        std::fs::remove_dir_all(&src_dir).ok();
    }
}
