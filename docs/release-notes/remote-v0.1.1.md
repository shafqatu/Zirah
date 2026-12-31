**Zirah Remote 0.1.1** brings Zirah Remote for work: over networks that block UDP, back by itself after a dropped line, a second step at sign-in, your keyboard, sound and microphone, copy and paste both ways, files, printing and several screens. The new things need Zirah 0.9.13 on the computer you connect to. With a Zirah on 0.9.12 it works as 0.1.0 did.

It talks over the same line as before: QUIC with TLS 1.3, its keys exchanged with X25519 and ML-KEM-768 together and checked with Ed25519 and ML-DSA-65. Over TCP port 443 it's the same line, packet for packet, so nothing weaker is ever taken there.

## What's new (with Zirah 0.9.13)

- **Over TCP port 443** where a network lets no UDP through, as in many hotels, trains and offices: when nothing comes back over UDP within 1.5 seconds, the app tries TCP 443 too. **This connection** says which way it went. When something else answers on 443 in the Zirah's place (a network's sign-in page, a network that opens sealed connections to look inside, a router), the app says so, with what to do, and never connects through it.
- **Back by itself** after a dropped line or after this computer slept, without your password, while the Zirah keeps your session (10 minutes, or what its owner chose). The one-time key it comes back with is kept only in memory. **Leave** ends the kept session there.
- **A second step.** When the Zirah's owner asks for one, the app asks for six numbers from your phone after the password.
- **Your keyboard.** The Zirah types with this computer's layout, and the bar says which. Text from an input method (Chinese, Japanese, Korean, the emoji picker) goes as text. On a Mac, ⌘ works as on a Mac keyboard plugged into the Zirah. In full screen this computer's shortcuts go to the Zirah, until ⌃⌥⇧L (Ctrl+Alt+Shift+L). Ctrl+Alt+Del stays with this computer: the bar's button, ⌃⌥⌫ on a Mac or Ctrl+Alt+End elsewhere opens the Zirah's lock and power menu.
- **Sound and your microphone.** The Zirah's sound plays here (the speaker in the bar mutes it), and its own speakers are quiet meanwhile. Your microphone goes to the Zirah only after you press its button, each time, and the Zirah's top bar shows **Their mic** while it's on.
- **Copy and paste, both ways.** Copying text now works. 0.1.0 already had its half, but Zirah 0.9.12 had none, so nothing went across. Pictures go too, and text longer than 60 KB. A copy your password manager marks as secret stays here, and the Zirah's copies reach this computer's clipboard only while the app's window has the keys.
- **Drop files on the window.** They go one at a time into the Zirah's Downloads, in a folder **From \<this computer\>**, with progress and **Stop**. Folders aren't sent.
- **Printing and Send to.** While you're in, the Zirah has a printer, **On \<this computer\>**. What's printed there comes to a card here with **Print…** and **Dismiss**: on a Mac, **Print…** opens the print sheet; on Windows and Linux, the PDF in your PDF app. **Send to** in the Zirah's Files puts files in this computer's Downloads, marked as downloaded. Unless you're working in the app's window, the app asks first, **Accept** or **Decline**.
- **Several screens.** A Zirah with two or more shows one at a time, with a switch in the bar (‹ 1 of 2 ›), and only the one you see is sent. With two or more screens here, full screen puts each of the Zirah's on one of yours.
- **Sharp on hi-DPI screens.** The app tells the Zirah its window's size and scale. When the Zirah covers its own screen for you, the picture is drawn for your window, pixel for pixel. On a line under about 1.8 Mbit/s it's drawn at 100% and scaled here, as before.
- **Long days.** When the Zirah's owner ends sessions after a set time, the app shows when, with a clock for the last 15 minutes and a note at 10, 5 and 1 minute.
- **Clearer words** when a Zirah ends a session: its time limit, too many wrong numbers, someone at the Zirah typing the password on its covered screen, a Zirah that stayed locked, or one that locked while its screen was covered for you (connect again with your password).
- **Through your company's relay.** When the Zirah uses one, an app already paired learns it from the Zirah each time it reaches the Zirah directly (never while pairing), and goes through it when the Zirah's own address doesn't answer. **This connection** says "through the relay".

## Safer

- A Zirah that was taken over could put its own words into the app's connection panel through its numbers (0.1.0; scripts were blocked). Now only numbers reach it.
- A Zirah can no longer make the app set aside huge amounts of memory: what it sends is read as it comes, 96 MB at most at once.
- What the Zirah sends waits for you, one at a time, and the app keeps 1 GB and 2% of its disk free. A file never takes the place of one already there ("name (2)"), and on Windows a file that Explorer reads by itself, such as a shortcut, gets .txt after its name.
- On a Mac the key tap, and on Windows the keyboard hook, are on only while your keys go to the Zirah.
- A relay's name never leads the app to one of this computer's own addresses.

## Which file

| Your computer | Download |
|---|---|
| Mac, with an Apple chip or Intel, macOS 11 or newer | `Zirah-Remote-0.1.1-macos-universal.dmg` (or the `.app.zip`) |
| Windows 10 or 11 on a PC | `Zirah-Remote-0.1.1-windows-x64-setup.exe` installs it; `…-windows-x64.exe` is the app on its own |
| Windows on ARM | `Zirah-Remote-0.1.1-windows-arm64-setup.exe` (or `…-windows-arm64.exe`) |
| Linux on a PC | `Zirah-Remote-0.1.1-linux-x86_64.deb` (Debian, Ubuntu) or the `.AppImage` |
| Linux on ARM | `Zirah-Remote-0.1.1-linux-aarch64.deb` or the `.AppImage` |

An app on 0.1.0 offers this update by itself; press **Update** in its side panel.

The apps aren't signed with a paid Apple or Microsoft certificate: the first time, choose **Open Anyway** on a Mac (System Settings › Privacy & Security) or **More info › Run anyway** on Windows. `SHA256SUMS` lists every file, signed with Zirah's release keys (`SHA256SUMS.gpg` and `SHA256SUMS.mldsa`), as Zirah's own releases are.

## Not yet

- A desk server for many people's desks, administrators' rules, and a knock secret of each pairing's own come in a later version.
- It doesn't carry the pointer's shape yet, and there's no Zirah Remote app for Zirah itself yet.
- The app's own words are in English only.
- To reach a Zirah in another home, its router must pass UDP port 4741 or TCP port 443 to it, both computers use Tailscale, or the Zirah goes through a relay its company runs.

## Good to know

Besides the Zirah you connect to, the app asks only GitHub: once a day whether a newer Zirah Remote is out, and when you press **Update**, for the new one ([the privacy page](https://zirah.org/privacy.html)).
If your Zirah goes through a relay its company runs, the app also looks up the relay's name and connects to it. The relay sees both computers' internet addresses, and when and how much they send, never the picture, what you type or your password.
On a Windows without Microsoft's WebView2 (Windows 11 has it), the installer downloads it from Microsoft; the app on its own needs it already there.

Sound and the microphone need a web view that can play and make Opus; where it can't, the app doesn't offer them, and the Zirah's own speakers keep playing. On a Mac, the system may ask about the microphone the first time you turn it on, and sending ⌘Tab or ⌘Space to the Zirah in full screen needs Zirah Remote turned on in System Settings › Privacy & Security › Accessibility.

Zirah 0.9.13's side of all this was tested in ARM virtual machines, with a test client in place of the app. The app's own code was tried partly through its built-in stand-in on a Mac, where its tests pass. Its Windows-only and Linux-only parts are first built for this release, and it hasn't yet been tried between two real computers.

It's free software under the GPL 3.0 or later; its source is in the zip and tar files at the bottom.
