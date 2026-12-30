**Zirah Remote 0.1.0** lets you see and use a Zirah computer from a Mac, a Windows PC or another Linux computer. It needs Zirah 0.9.12 or newer on the computer you connect to, and it replaces remote desktop by VNC.

It talks over Zirah's own line, made for slow lines: QUIC with TLS 1.3, its keys exchanged with X25519 and ML-KEM-768 together and checked with Ed25519 and ML-DSA-65, so it's safe against tomorrow's quantum computers too.

## Which file

| Your computer | Download |
|---|---|
| Mac, with an Apple chip or Intel, macOS 11 or newer | `Zirah-Remote-0.1.0-macos-universal.dmg` (or the `.app.zip`) |
| Windows 10 or 11 on a PC | `Zirah-Remote-0.1.0-windows-x64-setup.exe` installs it; `…-windows-x64.exe` is the app on its own |
| Windows on ARM | `Zirah-Remote-0.1.0-windows-arm64-setup.exe` (or `…-windows-arm64.exe`) |
| Linux on a PC | `Zirah-Remote-0.1.0-linux-x86_64.deb` (Debian, Ubuntu) or the `.AppImage` |
| Linux on ARM | `Zirah-Remote-0.1.0-linux-aarch64.deb` or the `.AppImage` |

The apps aren't signed with a paid Apple or Microsoft certificate: the first time, choose **Open Anyway** on a Mac (System Settings › Privacy & Security) or **More info › Run anyway** on Windows. `SHA256SUMS` lists every file, signed with Zirah's release keys (`SHA256SUMS.gpg` and `SHA256SUMS.mldsa`), as Zirah's own releases are.

## Pair it

1. On the Zirah, open Control Panel › Sharing & Casting and choose **Pair an app…** (it asks for an administrator's password). Six numbers show at the top right of its screen.
2. Type them in Zirah Remote, check that both sides show the same four words, and press **Pair**.
3. From then on the app signs in with your Zirah account's password, to **see and use** the screen or **only see** it. Zirah's top bar shows **Screen shared**, with **Stop**, while it's on.

Only paired apps get any answer: to everyone else, UDP port 4741 looks closed.

## Not yet

- It doesn't carry sound, the clipboard or the pointer's shape yet.
- It can't reach a Zirah in another home by itself; Tailscale can, when you let your tailnet reach that computer.
- There's no Zirah Remote app for Zirah itself yet.

## Good to know

Besides the Zirah you connect to, the app asks only GitHub: once a day whether a newer Zirah Remote is out, and when you press **Update**, for the new one ([the privacy page](https://zirah.org/privacy.html)). On a Windows without Microsoft's WebView2 (Windows 11 has it), the installer downloads it from Microsoft; the app on its own needs it already there. It's free software under the GPL 3.0 or later; its source is in the zip and tar files at the bottom.
