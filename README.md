# Zirah

Zirah is a Linux system for people who want privacy and security without
becoming Linux experts. It is built on Debian, with its own desktop and apps,
and runs on PCs (x86-64) and ARM computers (arm64).

**Status:** early development. Not ready for everyday use yet.

Website: https://shafqatu.github.io/Zirah/

## Try it

1. From [Releases](https://github.com/shafqatu/Zirah/releases), download
   **Zirah USB Maker** for your computer (Windows, macOS or Linux) and the
   Zirah image (`x86-64` for PCs).
2. Open USB Maker, choose the image and a USB stick (it will be erased).
3. Start your PC from the stick. If it asks about Secure Boot, USB Maker
   shows what to do.

## What's inside

- A simple desktop with a dock, six looks and a light or dark style
- Its own apps: Files, Notes, Terminal, Mail, Passwords, Pictures, Video,
  Music, Office, a PDF and book reader, and more
- Security on by default: firewall, apps ask before going online, USB
  devices ask before they work, an encrypted disk
- Apps from Flathub, and Windows apps through Wine
- Signed, automatic updates, with the previous version kept to go back to

More: [docs/apps.md](docs/apps.md).

## Build it yourself

On a Mac with Apple Silicon:

```bash
brew install lima
```

```bash
scripts/vm.sh create
```

```bash
make image
```

```bash
make run
```

`make` lists every command. The full guide: [docs/building.md](docs/building.md).
Every design decision: [docs/design.md](docs/design.md).

## Licence

Zirah is free software under the [GNU GPL, version 3 or later](LICENSE).
Pictures and documentation: CC BY-SA 4.0. Parts from others keep their own
licences: [CREDITS.md](CREDITS.md). The sources of the programs Zirah
builds itself (Wine, MuPDF, rclone and others): [SOURCES.md](SOURCES.md).
The Zirah name and logo: [TRADEMARKS.md](TRADEMARKS.md).
