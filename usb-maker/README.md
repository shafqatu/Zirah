# Zirah USB Maker

The app people download to put Zirah on a USB stick, so they can start a PC from it. It runs on Windows, macOS and Linux, on 64-bit Intel/AMD and ARM computers:

| Computer | Download |
|---|---|
| Mac (Apple Silicon and Intel) | `Zirah-USB-Maker-<version>-macos-universal.dmg` |
| Windows PC (x64) | `Zirah-USB-Maker-<version>-windows-x64-setup.exe`, or the `.exe` on its own |
| Windows on ARM | `Zirah-USB-Maker-<version>-windows-arm64-setup.exe`, or the `.exe` on its own |
| Linux, x86_64 | `Zirah-USB-Maker-<version>-linux-x86_64.AppImage` (or `.deb`) |
| Linux, ARM64 | `Zirah-USB-Maker-<version>-linux-aarch64.AppImage` (or `.deb`) |

There are no 32-bit builds: Zirah itself needs a 64-bit PC.

The design is on the Zirah design canvas: the boards "USB Maker, dressed as Zirah" (every screen) and "USB Maker in all six looks", next to the first flow. The window is dressed as Zirah itself, so people see what they're about to start: the look's own desktop behind glass panels (or bevels, in the classic looks), a side panel with the steps and Zirah's six looks to try, and, while the stick is written, a slideshow of 14 real Zirah screenshots. The desktops match what Zirah shows before you choose a wallpaper: a photo in Frosted, Glass and Gel, the look's pinstripes in Unix Classic and Gray Classic, a checker in Mono. On Zirah it opens in the desktop's own look. The screenshots were last taken on 16 Dec 2026 (the 14 Dec image); when the desktop changes, take them again (`ui/look/CREDITS.md` says how they were made).

## What it does

1. **Image.** Choose a Zirah image file (`.raw` or `.img`, also packed as `.zst` or `.xz`), or another system's ISO (below), or drop it on the window. It says what the image is (Zirah for 64-bit PCs, or for ARM), how big it is and when it was built. It refuses an image whose partition table describes more than the file holds (a build that's cut short or still running) and, like `scripts/usb.sh`, warns when a newer Zirah build sits next to it.

   **Downloads.** When Zirah releases are published, the Download card offers the newest one, for a 64-bit PC or an ARM computer (it starts on this computer's kind; on a Mac, on "64-bit PC"). See [Releases](#releases) for what it fetches and checks. Downloads go to Downloads › Zirah and stay there for the next stick, with a "Delete it" link on the last screen. A download that stops (a quit, a restart, a dropped connection) is offered again and carries on where it left off.

   **Images in parts.** A release's `.zst` over 2 GB comes in numbered parts (`zirah_0.22.0_x86-64.raw.zst.001`, `.002`, …). Choosing any of them finds the rest in the same folder and joins them as they're written. A part missing in between is told at once, naming it. Nothing is erased until the image has been read through, in the background while the stick is chosen: with the release's description beside it (`zirah_<version>_<arch>.json`) each file's SHA-256 is compared with it, and with Zirah's signed list there too (`SHA256SUMS` with its `.gpg` and `.mldsa` signatures) it's "Signed by Zirah"; without them it's unpacked once to the end, so a missing last part or a download cut short can't cost the stick. "Erase and write" waits for that check.

   **ISOs.** It also writes other systems' `.iso` files (also packed as `.zst` or `.xz`), byte for byte, as other USB writers' "DD mode" does. That works for "hybrid" ISOs, which carry a partition table of their own next to the ISO one: most Linux installers and live systems are made this way (Debian and Arch with an MBR, Ubuntu and Fedora with a GPT). It says which: with a startup (EFI) partition the stick starts the UEFI way; without one (old `isohybrid` ISOs) it warns that the PC must start the older BIOS way. ISOs made only for DVDs, with no partition table (Windows install discs, for one, and UDF-only discs), can't start a PC from a copy on a stick, so it refuses them and says why rather than writing a stick that won't start; copying their files onto a FAT or NTFS stick, as Windows-specific tools do, isn't something it does. An ISO that holds less than it says (a download that stopped early) is refused like an incomplete Zirah build. After an ISO is written, the start-up steps are the general ones (the boot menu keys, Secure Boot, BIOS start-up) instead of Zirah's, and the slideshow becomes "Meet Zirah". Zirah's own `.iso` (from 0.9.12) isn't "an ISO": with its startup (EFI) partition and Zirah system it's Zirah, with Zirah's start-up steps, the Secure Boot card and the slideshow. It's written byte for byte too; its ISO 9660 part, in its first MiB, is only for DVD drives and tools that want an `.iso`.

   **Room on the stick.** A Zirah image whose `/usr` is its last partition (every one from 0.9.12, the `.iso` included) needs `/usr`'s start + 4 GiB + 1 GiB + 1 MiB: its first start grows `/usr`'s partition to the 4 GiB slot the stick's partition definitions give it, so later versions fit, then makes a place of at least 1 GiB for files and settings. That is about 5.5 GB, any 8 GB stick. Any other Zirah image needs the end of its last partition + 1 GiB + 1 MiB.
2. **USB stick.** Only USB sticks, SD cards and other removable disks are listed: never the computer's own disks, never the disk it started from. Sticks that are too small for the image are greyed out, and so are disks over 300 GB (usually backup drives) unless "Allow disks over 300 GB" is ticked. Each stick shows what's on it now.
3. **Write.** A confirmation names the stick and what's on it, and you type the stick's short name (`disk4`, `Disk 2`, `sdb`) to erase it. Only then does the computer ask for an administrator's password. The app writes the image, reads the whole stick back past any cache and compares SHA-256 fingerprints, then ejects it and shows how to start a PC from it, with pictures of the blue key screen a PC with Secure Boot on shows the first time ("Show me how").

If the stick is unplugged or swapped between confirming and writing, nothing is written. If the image changes while it's written, or what's read back differs, it says so and where.

### How each system is asked for permission

| | Asked when | How |
|---|---|---|
| macOS | Erase and write | `/usr/libexec/authopen` shows the system's own password window and hands the app that one disk. Nothing is installed and nothing keeps running as root. |
| Windows | Erase and write | The app starts a short-lived copy of itself as administrator (the UAC prompt). That copy locks and dismounts the stick's volumes, clears its partition table, writes `\\.\PhysicalDriveN`, checks it and exits; progress comes back over a named pipe. |
| Linux | Erase and write | udisks unmounts the stick and opens it after polkit asks (on Zirah, in Zirah's own password card). Run as root, it unmounts and opens the disk itself. |

## First time you open it

The builds aren't signed yet, so each system asks once:

- **macOS:** open the `.dmg` and drag Zirah USB Maker to Applications. The first time, macOS says it can't check the app: open System Settings › Privacy & Security and choose **Open Anyway**.
- **Windows:** SmartScreen says "Windows protected your PC": choose **More info › Run anyway**. Windows 11 has the WebView2 runtime the window needs; the installer fetches it on older Windows 10.
- **Linux:** make the AppImage executable (`chmod +x Zirah-USB-Maker-*.AppImage`) and run it. The `.deb` needs udisks2, which desktop systems have.

After writing on Windows, Windows may offer to format the stick, because it can't read Zirah's partitions. Choose **Cancel**.

## Building

Everything is in this folder:

```
usb-maker/
  core/          the engine (Rust): disks, images, writing and checking, the Windows helper
  src-tauri/     the app (Tauri 2): commands, the command line, icons, bundle settings
  ui/            the window: plain HTML, CSS and JavaScript, fonts included
  scripts/       build and test scripts
```

The workflow `.github/workflows/usb-maker.yml` (at the repository root) builds all five downloads on GitHub's runners on each push that changes `usb-maker/`, and uploads them to the run. Its releases, `usb-maker-v<version>` (from 0.9.9 one of its own, made only when its code changes, never marked latest), are made from a run's builds by `scripts/publish.sh usb-maker FOLDER COMMIT`, with a `SHA256SUMS` signed with Zirah's release keys; the workflow doesn't make them.

### On this Mac

Needs Rust with both Mac targets, and Node.js (for the Tauri command-line tool, installed into `node_modules/`):

```bash
rustup target add aarch64-apple-darwin x86_64-apple-darwin
```

```bash
scripts/build-macos.sh
```

The `.dmg` and a zipped `.app` land in `dist/`; one app for Apple Silicon and Intel Macs.

### Windows and Linux

These are built on their own systems, which CI does. To build by hand:

- **Windows** (x64 or ARM64 PC, with Rust's MSVC tools and Node.js): `.\scripts\build-windows.ps1`, or `-Arch arm64`.
- **Linux** (x86_64 or aarch64): install the packages listed at the top of `scripts/build-linux.sh`, then run it. Build on the oldest system you want to support; CI uses Ubuntu 22.04.

### Signing and notarising

Without signing, people see the warnings above. When there's money and a decision for it:

- **macOS:** an Apple Developer ID ($99 a year). Set `APPLE_SIGNING_IDENTITY` (and `APPLE_ID`, `APPLE_PASSWORD`, `APPLE_TEAM_ID` to notarise) before `scripts/build-macos.sh`, or the same names plus `APPLE_CERTIFICATE` (the `.p12`, base64) and `APPLE_CERTIFICATE_PASSWORD` as repository secrets for CI. Without them the app is ad-hoc signed.
- **Windows:** set `ZIRAH_WINDOWS_SIGN_COMMAND` (a command that signs the file named `%1`), locally or as a repository secret. Options are a code-signing certificate on a token or cloud HSM, Microsoft's Artifact Signing (only for some organisations for now), or SignPath's free signing for open-source projects.

## Testing

None of the tests touch a real disk:

```bash
scripts/test.sh
```

It runs the engine's tests, then writes an image (the newest `out/x86-64-hardware` build, or one you name) and reads it back three ways: to a file standing in for a stick, to a disk image attached as a device on macOS (`hdiutil`, so unmounting, the raw device and ejecting are used too), and from the window itself, which goes through the whole flow on its own and quits. Last, it packs a made-up image into parts with `scripts/image-pack.py` (as a release does, with small parts), checks and writes it from the second part, and makes sure a part missing in between or at the end, or a damaged one, is refused with nothing written; then the window writes it too.

The engine's tests also check signed lists against real GnuPG and OpenSSL signatures (`core/tests/fixtures`), refuse test-key signatures with Zirah's release keys, and download a release from a local server that cuts the connection halfway, so carrying on is tested.

The pieces it uses, for trying things by hand:

- `ZIRAH_USB_TEST_TARGET=/path/file.img` lists that file as a stick named `test`.
- `ZIRAH_USB_ALLOW_DISK_IMAGES=1` also lists attached disk images (macOS) and loop devices (Linux).
- `ZIRAH_USB_AUTOTEST_IMAGE=/path/image.raw` makes the window go through the flow by itself and quit (exit code 0 when it wrote and checked the test target).
- `ZIRAH_THEME="Gray Classic"` picks a theme.
- The command line: `zirah-usb-maker list`, `inspect IMAGE`, `check IMAGE` (the read-through before erasing), `write IMAGE DISK`, `latest` and `download [x86-64|arm64] [--to DIR]`. `write` checks the image first, then asks you to type the stick's short name, like the window.
- `ZIRAH_USB_RELEASES_URL=http://127.0.0.1:PORT/owner/repo/releases` points downloads at a local server laid out like GitHub's (plain http only to this computer). The signatures are still checked against Zirah's release keys.

To look at the window in a browser, serve `ui/` (`python3 -m http.server -d ui`) and open `index.html?theme=Gel&computer=Windows&go=Confirm`. A stand-in for the engine (`ui/mock.js`) answers with sample sticks; `go` is any screen (Image, Image ready, No stick, Stick, Confirm, Writing, Verifying, Done), `&fail=1` ends on the Problem screen, `&nostick=1` lists no sticks, and `&hold=0.64` stops writing at 64% (`&hold=v0.4` stops the check at 40%). For images in parts and downloads: `&parts=3` (a split `.zst`), `&signed=1`, `&downloaded=1`, `&pre=0.41` (its check held at 41%), `&missing=1`, `&dl=offer|resume|fake` (a release to download; `fake` isn't signed), `&dlgo=0.78` (the download held at 78%) and `&arch=arm64`. A release offered is a 0.9.12-style one with an `.iso` for each architecture (x86-64's on SourceForge, arm64's on GitHub); `&dlold=1` offers one from before (a `.raw.zst` in parts), and `&from=sf` one whose list came from SourceForge as GitHub didn't answer. `&iso=zirah` is a Zirah `.iso` with its signed list beside it, `&iso=zirahshort` one cut short. In the app, the stand-in does nothing.

Writing a real stick is for a person to do, with a stick whose contents they don't need.

## Releases

Zirah's images are published as GitHub releases by `scripts/publish.sh image` (at the repository root), one release per version, tagged `v<version>` and marked Latest. Each holds, for each architecture, the image and `zirah_<version>_<arch>.json`, its description (sizes and SHA-256), plus one `SHA256SUMS` naming every file, signed with Zirah's release GnuPG key (`SHA256SUMS.gpg`) and ML-DSA-65 key (`SHA256SUMS.mldsa`, context `zirah-images`). From 0.9.12 the image is `zirah_<version>_<arch>.iso`, described under `iso` (`name`, `size`, `sha256`, `urls`), and written byte for byte; before, it was `zirah_<version>_<arch>.raw.zst` (or its numbered parts over 2 GB), described under `raw`, `zst` and `parts`. 0.9.12's descriptions have both, `raw` being the `.iso`'s own bytes, for USB Makers before 0.3.0; later ones may have only `iso`. USB Maker 0.3.0 takes the `.iso` whenever there is one.

An `.iso` too big for a GitHub release file isn't in the release: its description's `urls` then give its https addresses, tried in order (for x86-64, `https://downloads.sourceforge.net/project/zirah/v<version>/<name>`). Empty `urls` mean it's in the release. Either way the description is named in the signed list, so every byte is still checked against Zirah's signatures.

**The SourceForge mirror.** Zirah's stick downloads are mirrored at `https://downloads.sourceforge.net/project/zirah` (`MIRROR` in `core/src/download.rs`; `ZIRAH_RELEASES_MIRROR` when building overrides it, empty for none): `v<version>/` holds each release's images, descriptions and signed list, `latest/` a copy of the newest signed list and its two signatures. When GitHub doesn't answer, or fails part-way, for the signed list or a file, USB Maker reads the list from `latest/`, checks both signatures exactly as for GitHub, and takes the description and the files from `v<version>/`. A list that isn't Zirah's is told, never passed over for the mirror's copy. The window says where each file comes from ("From SourceForge, as GitHub didn’t answer"). Redirects (SourceForge hands each download to one of its mirrors) are followed by USB Maker itself, https only, with the byte range asked for on each hop; a mirror that ignores ranges sends the whole file, which is then taken from the start. For tests, `ZIRAH_USB_MIRROR_URL` points at a local server laid out the same way (with `ZIRAH_USB_RELEASES_URL` set and this not, there's no mirror).

The repository is `shafqatu/Zirah` (`RELEASES_REPO` in `core/src/download.rs`); `ZIRAH_RELEASES_REPO=owner/repo` when building overrides it, for a fork (the CI workflow passes the repository variable of that name, if set). Until the repository is public and its newest release holds images, the Download card says no release is published yet. A release also carries USB Maker itself, listed and signed in the same `SHA256SUMS`; those names are passed over, as images are found only through the `zirah_<version>_<arch>.json` files.

The description's `name` ("Zirah 0.9 Beta") is shown wherever the version would be: the Download card, the image check, the confirmation and the last screen. It is shown only when it is "Zirah", this version's number (x.y.0 may be x.y) and " Beta" or " RC" matching its `stage`, so a description beside a local image can't put other words in the window; otherwise "Zirah <version>". A beta's Download card adds "A beta: things may still change or break.", and its image check the installer's line, "This is a beta of Zirah: things may still change or break, so keep a copy of anything important." (a release candidate: "nearly finished").

USB Maker asks `releases/latest/download/SHA256SUMS` for where the newest release is, fetches the list and both signatures from that release and checks them with the public keys built into it (`keys/release/`), both of which must hold. It reads the list again every time, never from an earlier run. The descriptions must match the signed list; then each file is downloaded in 32 MiB pieces with HTTP ranges into `<name>.part`, and gets its real name only after its SHA-256 matches. The downloaded folder holds everything a chosen image needs (parts, description, signed list), so choosing it later is "Signed by Zirah" too. After writing, the stick's SHA-256 is compared with the raw image's in the description. The connection uses rustls with ring and Mozilla's root certificates (webpki-roots), so nothing depends on the system's TLS; what proves a download is Zirah's is the signed list, not the connection.

## Licences

USB Maker is GPL-3.0-or-later, like the rest of Zirah. Every build carries the licence and the notices of everything in it that isn't Zirah's: `LICENSE.txt` and `THIRD-PARTY-NOTICES.txt` in the installed app's resources, and `zirah-usb-maker licences` prints both (the Windows `.exe` on its own has them only that way). `scripts/notices.py` writes `src-tauri/THIRD-PARTY-NOTICES.txt` from the fonts' notices and every crate's licence and notice files (`../scripts/notices/cargo-notices.py`, all platforms' crates); the build scripts run it first, and a crate with no licence at all stops it.

The fonts in `ui/fonts/` are Inter, IBM Plex Sans, Chivo and Pixelify Sans (SIL Open Font License 1.1) and JetBrains Mono (Apache 2.0, per the Debian package); their notices are next to them.

The pictures in `ui/look/` are Zirah's own: screenshots of Zirah and three of its wallpapers (from `branding/wallpapers`). Those three are photographs used under the Unsplash License; `ui/look/CREDITS.md` names the photographers.
