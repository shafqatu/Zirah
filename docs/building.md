# Building Zirah

How to build, run and release Zirah. What Zirah is: [README](../README.md). What's on the desktop: [apps.md](apps.md). Every design decision: [design.md](design.md).

## Build on a Mac

Images are built inside a small Debian 13 virtual machine managed by [Lima](https://lima-vm.io), and booted on the Mac with QEMU.

Every command below also has a short `make` name, and `make` on its own lists them all with what each does (the `Makefile` at the top; each runs a script in `scripts/` and prints it). The everyday ones:

```bash
make compile APP=notes
```

```bash
make image
```

```bash
make run
```

`make compile` checks a change in a minute or two without making an image; `make push APP=notes` then puts that app into the machine `make run` started, in seconds (development arm64 images: it swaps in only the files that changed, keeps each one's owner, mode and capabilities, and an app that's open keeps its old copy until reopened; `scripts/push.py`); `make image` builds one only when something changed since the last; `make status` says which images in `out/` are out of date and what is running; `make doctor` checks that the Mac and the build VM are ready.

### One-time setup

```bash
brew install lima
```

```bash
scripts/vm.sh create
```

This creates the `ferrix-build` VM: Debian 13, arm64, using Apple's virtualization framework. It also installs mkosi, plus the emulators needed to build x86_64 images.

### Build and boot

```bash
scripts/build.sh arm64
```

```bash
scripts/run.sh arm64
```

- arm64 images boot natively and quickly on Apple Silicon.
- x86_64 images build in an emulated x86-64 build root (their programs compile natively with Debian's x86-64 cross compiler, docs/design.md, "x86-64 compiled natively") and boot in an emulated PC, which is slower but works (`ZIRAH_X86_EMULATED=1 scripts/build.sh x86-64 …` compiles them under emulation too, the old way, hours longer):

```bash
scripts/build.sh x86-64
```

```bash
scripts/run.sh x86-64
```

Add `--gui` to `scripts/run.sh` for a window that boots like a real PC, with the Zirah splash, or `--usb` to attach the image as a USB stick. Press Ctrl-A then X to quit the text console. The VM runs on its own copy of the image (`out/<target>/vm-disk.img`, an instant APFS clone made again after each build), sized as a 16 GB disk; Zirah grows into it on first boot, as it does on a USB stick.

Development images have a test account for the login screen: user `dev`, password `zirah`. The serial console logs in as root automatically. Both are for testing only and must never be shipped (the release profile, still to come, turns them off with `ZIRAH_DEV=0`).


## Working on the apps

The shell, the greeter and the apps live in `src/` and are compiled into the image by `mkosi.build.chroot`. To iterate without a full image build, compile them in the build VM (all of them, or the folders of `src/` named in `APP=`; `make apps` lists them):

```bash
make compile APP="shell notes"
```

It builds in the VM's `/var/tmp/ferrix-dev` with the image's settings but no debugging information, two jobs at a time (`JOBS=`), and never alongside an image build: while one runs it says so and stops, as the VM's memory isn't enough for both (`scripts/dev.sh`). `make tests` builds and runs the test programs offscreen (`APP=clocks` for one), and `make check` runs those, the compile and the QML check (`qmllint`, `scripts/lint.sh`) together.

Those run as ARM programs, and that hides what only an Intel or AMD PC shows. Until 0.9.3 saved passwords didn't come back after a restart and no 32-bit Windows program ran on such a PC, and every ARM test passed. So before a release, after its x86-64 image:

```bash
make tests-intel
```

It runs the same test programs as Intel programs, under emulation in the build VM (`scripts/intel-tests.sh` says which few the emulator itself can't judge, and how to run them in a real Intel machine).

Inside a running image, the shell's messages are in the user's journal, and Wayfire's in the login's runtime folder:

```bash
journalctl -b -t zirah-shell
```

## Boot a real PC from a USB stick

VM images leave out device firmware to stay small. The `hardware` profile adds it (graphics, Wi-Fi, audio, CPU microcode) and makes the screen the main console:

```bash
scripts/build.sh x86-64 hardware
```

Then write it to a USB stick. Run the script without a disk first to list external disks:

```bash
scripts/usb.sh
```

```bash
scripts/usb.sh disk4
```

The image carries little empty room: on first boot Zirah grows its system partition to fill the stick. The script erases the whole stick. It only accepts an external whole disk, refuses disks over 300 GB, shows what is on the disk, and asks you to type its name before writing. On the PC, turn Secure Boot off (Zirah isn't signed yet) and pick the USB stick from the boot menu. Zirah's own boot menu then shows for 4 seconds with two entries: the normal one, and **Zirah (safe graphics)**, which draws the desktop in software on the firmware's screen. Use that one if the login screen doesn't appear (some NVIDIA cards with the open nouveau driver, very new GPUs): it is slower, but works on any card.

To check the image in QEMU first, boot it as a USB stick, the way the PC will see it (`--gui` for a window with the login screen; without it you get a text console):

```bash
scripts/run.sh x86-64-hardware --usb --gui
```

### If this PC uses Secure Boot

The install stick (the `sealed` profile, `scripts/build.sh x86-64 sealed`, written with Zirah USB Maker or `scripts/usb.sh`) is signed with Zirah's key and carries that key on its start-up partition as `zirah-mok.der`. A PC with Secure Boot on starts only what it trusts, so the first time the stick starts on such a PC, a blue key screen (shim's MokManager, the PC's own screen, not Zirah's) asks once to trust the key. Use the arrow keys and Enter; the mouse doesn't work there:

1. **Press a key within 10 seconds** at "Press any key to perform MOK management".
2. Choose **Enroll key from disk**.
3. Choose the stick, then **zirah-mok.der**.
4. Choose **Continue**.
5. Choose **Yes** (the menu lists No above Yes).
6. Choose **Reboot**. The stick then starts Zirah; each PC asks only once.

Missed the 10 seconds? Restart with the stick in: the blue screen comes back. Zirah USB Maker shows these steps with pictures after it writes a stick ("Show me how" on its last screen).

The other way: turn Secure Boot off in the PC's firmware settings (often a key like F2, F10, F12 or Del as it starts). Zirah starts without the key, and once Zirah is installed you can turn Secure Boot on again: the installer gets the PC ready for it.

## Making a release

Builds signed with Zirah's real keys, which live only in an encrypted disk image on this Mac and its copy on a USB stick. Making and backing up the keys, once, step by step: [keys/README.md](../keys/README.md).

What a release is called comes from [scripts/release.conf](../scripts/release.conf), in the commit it's built from: `Stage=beta` makes 0.9.0 "Zirah 0.9 Beta", on the beta update channel; `Stage=` (nothing) and `Channel=stable` make 1.0.0 plain "Zirah 1.0". Each update brings its own, so the first finished release drops "Beta" on every computer that takes it and moves them to Stable (unless their owner picked a channel). Then each release (the first one: 0.9.0, beta):

```bash
scripts/release-keys.sh mount        # asks for the passphrase; read-only
ZIRAH_UPDATE_URL='https://github.com/shafqatu/Zirah/releases/download/{arch}-{channel}' \
ZIRAH_PROJECT_URL=https://github.com/shafqatu/Zirah \
ZIRAH_BUILD_BY=release scripts/build.sh x86-64 sealed,hardware 0.9.0 --release
scripts/publish.sh add x86-64-sealed-hardware 0.9.0 beta        # the update (a finished one: stable, then beta too)
scripts/publish.sh image x86-64-sealed-hardware 0.9.0              # the stick image; says if USB Maker or Zirah for Mac is due
scripts/release-keys.sh unmount
scripts/publish.sh how github     # the gh commands that upload it; prints only
```

A release is built from a commit (no uncommitted changes), pushed to GitHub first: the release `v0.9.0` points at it, so its source is the "Source code" download beside the images. The image release holds only Zirah's own files (from 0.9.9).

USB Maker, Zirah for Mac and Zirah Remote have releases of their own (`usb-maker-v<version>`, `mac-v<version>`, `remote-v<version>`), made only when their own code has changed; `publish.sh image` says when one is due. They are never marked latest: USB Maker and Zirah for Mac find Zirah through the latest release, which must always be a Zirah image release (Zirah Remote finds its own newest `remote-v` release in GitHub's list). With the key image mounted:

```bash
git fetch zirah --tags                                             # the tools' releases so far
# USB Maker (raise its version in usb-maker/ first): the builds of the workflow's run for that commit
run=$(gh run list --repo shafqatu/Zirah --workflow 'USB Maker' --branch main --status success --limit 1 --json databaseId --jq '.[0].databaseId')
gh run download "$run" --repo shafqatu/Zirah --pattern 'zirah-usb-maker-*' --dir out/usb-maker-builds
scripts/publish.sh usb-maker out/usb-maker-builds "$(gh run view "$run" --repo shafqatu/Zirah --json headSha --jq .headSha)"
# Zirah for Mac: its version comes from its tag, so pushing the tag builds it
git push zirah COMMIT:refs/tags/mac-v0.9.9
run=$(gh run list --repo shafqatu/Zirah --workflow 'Zirah for Mac' --branch mac-v0.9.9 --status success --limit 1 --json databaseId --jq '.[0].databaseId')
gh run download "$run" --repo shafqatu/Zirah --pattern 'zirah-for-mac' --dir out/mac-builds
scripts/publish.sh mac out/mac-builds COMMIT
# Zirah Remote (raise its version in remote-app/src-tauri/tauri.conf.json first): the five builds of the workflow's run
run=$(gh run list --repo shafqatu/Zirah --workflow 'Zirah Remote' --branch main --status success --limit 1 --json databaseId --jq '.[0].databaseId')
gh run download "$run" --repo shafqatu/Zirah --pattern 'zirah-remote-*' --dir out/remote-builds
scripts/publish.sh remote out/remote-builds "$(gh run view "$run" --repo shafqatu/Zirah --json headSha --jq .headSha)"
scripts/publish.sh how github     # their gh commands come first: the image release's notes link to them
```

GitHub Actions keeps a run's builds 90 days. A tool's release is never taken down; the two-releases rule is for Zirah's image releases only.

Or all of it in one command, which also runs the tests, uploads, and asks before it publishes:

```bash
scripts/release-keys.sh mount                      # you: the passphrase
make release VERSION=0.9.9                         # scripts/release.sh 0.9.9
make release VERSION=0.9.9 STATUS=1                # what's done, what runs
make release VERSION=0.9.9 TEST=1 ARCHES=arm64     # a rehearsal: development keys, nothing leaves the Mac
```

It does the steps above in order for both chips, with the update and fresh-install tests in QEMU, the uploads as each chip's files are ready, and the public check at the end; it stops only when a check fails, and run again it goes on after the last step that finished. It never opens the key image and never takes an older release down. Details: docs/design.md, "One command for a release".

The release build has no development account or wording, keeps the keys in the build VM's memory only while it runs, checks its own result, and refuses the development keys or an address that isn't https. `out/publish/` is the signed folder for any static web host: `scripts/publish.sh how` says how to upload it (nothing uploads it for you), and `ZIRAH_UPDATE_URL` is where it will be. `--release-test` and `scripts/publish.sh --test` do the same with a TEST RELEASE key image (`scripts/release-keys.sh --test create`) and a local address, for trying it in QEMU. Details: docs/design.md, "Release builds, keys and publishing".

## Staying in step with Debian

Every image build takes Debian 13's newest packages, so a rebuild catches up by itself. Installed Zirah has no apt, though: a Debian fix reaches people only with the next version. To see what the released one (the newest in `out/publish`, both chips, with its add-ons) doesn't have yet:

```bash
make debian-check
```

It lists security fixes to release soon (the kernel, Firefox, OpenSSL, what opens files from others…; the list is `URGENT` in `scripts/debian-check.py`), other security fixes, ordinary updates, and newer versions of what Debian doesn't update for us: Wine, rclone, Rosenpass, xwayland-satellite, Tailscale, the AI's engine (llama.cpp) and captions' (whisper.cpp), each with the file its version is set in. What it doesn't watch (Hangover and its parts, the pictures add-on's stable-diffusion.cpp, add-on labels) and every patch and workaround waiting for others are in `docs/hand-made.md`. `VERSION=0.9.3` checks a release build before you publish it.

It also lists holes that are known but that Debian 13 hasn't fixed yet, a line for each package, with the version that has the fix. Holes Debian calls minor are only counted, and so are those listed with a reason in `LOOKED_AT` in the script or closed by our own patches (`src/*/fixes/*.patch`, which name them). The libraries built into Zirah's own Go programs (`zirah-friend-line`) are looked at more closely: there Debian's "minor" doesn't count, and only holes in functions that are really in the program are listed.

To have this Mac look every morning at 10:00, or when it next wakes:

```bash
make debian-check-daily
```

It notifies you only when it matters: the day a fix to release soon appears (then weekly while it's missing), once a week for other security fixes, the day a hole without a fix turns up on CISA's list of those attackers use, once a week when there are new holes without a fix in what faces strangers (the kernel's aside), and when no check has worked for three days. The last report is in `out/debian-check/report.txt`. `make debian-check-off` stops it.

A new version's packages are read from its image once, with the build VM running. Run `make debian-check VERSION=…` right after building: the versions of the libraries built into our programs aren't in the image, so the first check notes Debian's newest, which the build has just taken. Add-ons note theirs as they're built (`out/<target>/packages/`). Not covered: the libraries inside rclone, Rosenpass and xwayland-satellite (a newer version of those is shown), the pictures add-on's stable-diffusion.cpp, which is set to one commit (`mkosi/addons/ai-pictures/sources.sh`), and Wine's Mono and Gecko, which go with the Wine version.

## Branding

The logo and splash images start as SVGs in `branding/`. After changing one, render the PNGs the image uses, then commit them:

```bash
scripts/branding.sh
```

## Layout

| Path | What it is |
|---|---|
| `docs/design.md` | Every design decision, and the build roadmap |
| `mkosi/` | The image definition: packages, architecture-specific settings, and files copied into the image |
| `mkosi/mkosi.profiles/` | Optional additions, such as `hardware` for real PCs |
| `mkosi/mkosi.images/initrd/` | Zirah's initrd: mkosi's standard recipe plus the boot splash |
| `mkosi/mkosi.branding/` | Files for both the image and the initrd: os-release, the Plymouth theme |
| `branding/` | Logo and splash sources (SVG), exported from the design canvas |
| `packages/` | Zirah's own Debian packages, built by `scripts/build.sh` |
| `src/` | The shell (`src/shell`), the login screen (`src/greeter`), Files (`src/files`), Notes (`src/notes`), Terminal (`src/terminal`), Control Panel (`src/controlpanel`), Task Manager (`src/taskmanager`), Console (`src/console`), Disk Usage (`src/diskusage`), their shared QML (`src/ui`) and C++ (`src/common`), the root helper for uninstalling apps (`src/admin`), the keyring (`src/keyring`), Calculator, Zirah Reader, Mail, Passwords and its Firefox add-on (`src/calculator`, `src/reader`, `src/mail`, `src/passwords`, `src/passwords-firefox`), and the Wayfire plugin that draws window frames (`src/decoration`) |
| `build/lima-zirah.yaml` | The build VM definition |
| `scripts/` | `vm.sh` manages the build VM, `build.sh` builds an image, `run.sh` boots it in QEMU, `usb.sh` writes it to a USB stick, `branding.sh` renders the branding PNGs, `lint.sh` checks the QML, `debian-check.py` finds Debian fixes the released Zirah doesn't have |
| `out/` | Built images (not committed) |
