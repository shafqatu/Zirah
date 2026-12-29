# Zirah's signing keys

Zirah signs its start files, its system, its updates and its add-ons with
keys that only you hold. They live in one encrypted disk image on your Mac
and a copy of it on a USB stick. This folder holds only their public parts
(`release/`, made by the script); the private parts never come here.
What each key signs: docs/design.md, "Release builds, keys and publishing".

You do every step below in your own Terminal. Nobody else, Claude included,
needs to see or type your passphrase.

## Make the keys (once)

1. Make sure the build VM is running (its GnuPG makes the update key):
   `scripts/vm.sh status` (if it's stopped: `scripts/vm.sh start`).
2. Think of a passphrase: four or five unrelated words is good. Write it on
   paper and keep the paper somewhere safe, away from the USB stick.
   Without it the keys are gone for good.
3. Run:

       scripts/release-keys.sh create

   It asks for the passphrase twice (nothing shows while you type), makes
   `~/Zirah release keys.dmg`, makes the four keys inside it, writes their
   public parts to `keys/release/`, prints their fingerprints and closes the
   image again.
4. Commit `keys/release/` (public parts only; git ignores anything private).

## Back them up (once, now)

1. `scripts/release-keys.sh backup` prints these steps again with your
   file names.
2. Plug in a USB stick you use only for this. If it's new, erase it in Disk
   Utility (APFS or ExFAT) and give it a name, e.g. ZIRAHKEYS.
3. Copy the image onto it:

       cp ~/"Zirah release keys.dmg" /Volumes/ZIRAHKEYS/

4. Check the copy is identical:

       scripts/release-keys.sh backup "/Volumes/ZIRAHKEYS/Zirah release keys.dmg"

5. Check the copy opens with your passphrase, then close it:

       hdiutil attach -readonly "/Volumes/ZIRAHKEYS/Zirah release keys.dmg"
       scripts/release-keys.sh status
       hdiutil detach "/Volumes/Zirah release keys"

   The fingerprints must be the same as in `keys/release/README.md`.
6. Eject the stick (`diskutil eject /Volumes/ZIRAHKEYS`) and put it away,
   in a different place from the paper with the passphrase.

## Make a release

    scripts/release-keys.sh mount
    ZIRAH_UPDATE_URL='https://github.com/shafqatu/Zirah/releases/download/{arch}-{channel}' \
    ZIRAH_PROJECT_URL=https://github.com/shafqatu/Zirah \
    ZIRAH_BUILD_BY=release scripts/build.sh x86-64 sealed,hardware 1.0.0 --release
    scripts/publish.sh add x86-64-sealed-hardware 1.0.0 stable
    scripts/release-keys.sh unmount
    scripts/publish.sh how github

`mount` asks for the passphrase and opens the image read-only. The build
copies the keys into the build VM's memory for that build only. Upload
`out/publish/` with the commands `scripts/publish.sh how github` prints (one
GitHub release per architecture and channel, e.g. `x86-64-stable`; nothing is
uploaded for you). Keep `ZIRAH_UPDATE_URL` the same for every release: installed
computers look there.

## The download mirror's upload key

The image also holds `sourceforge/upload_ed25519`, the SSH key that uploads
each release's downloads to SourceForge (`scripts/publish.sh mirror`). It
signs nothing anyone checks, so it's never exported to `keys/release/`.
`create` makes it; for an image made before it:

    scripts/release-keys.sh sourceforge-key

That opens the image writable for a moment, adds the key if it isn't there,
and prints its public half: paste that into your SourceForge account's SSH
settings. Put the account's user name in the main checkout's
`out/release-local.conf` (never committed) as `SourceForgeUser=NAME`. Then,
with the image open, `scripts/publish.sh mirror-login` says whether
SourceForge takes the key.

## If something goes wrong

- **A build was stopped hard** (the Mac slept, Ctrl-C twice):
  `scripts/release-keys.sh status` says whether keys are still in the build
  VM's memory, and `scripts/release-keys.sh unmount` clears them.
- **The Mac is lost or broken:** the USB stick's copy and your passphrase are
  all you need on a new Mac: copy the image back to your home folder.
- **The keys may have been seen by someone else:** stop publishing with them
  and make new ones; installed computers need an update that brings the new
  public keys before the old ones are retired (docs/design.md).
