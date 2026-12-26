# Earbuds: AirPods, Galaxy Buds and any other headphones

Designed on the canvas boards AirPods and AirPodsDesktop, built 20 December
2026 for 0.9.6. One service and one set of screens for every make; they show
only what the model in your ears can do.

| | AirPods | Galaxy Buds | Any other |
|---|---|---|---|
| Battery | left, right, case (while it's open) | left, right, case | one, if they say |
| Noise control | Off, Cancellation, Adaptive, Transparency | Off, Cancellation, Adaptive, Ambient sound | their own buttons |
| A bud comes out: the music pauses | yes | yes | no |
| Conversation Awareness, buttons, holding | yes | yes (no stem on older ones: a touch) | no |
| The case opens: a card, or they connect | yes | no (the case doesn't say) | no |
| Music in stereo while the microphone is on | yes, with the "aac" add-on (else headset mode) | headset mode | headset mode |
| Move between this computer and an iPhone | by hand: disconnect here, choose them there | Samsung's own switch | no |

Not possible from here: Find My, updates, Siri, the hearing test. Answering a
call with a press isn't either: the press says play or pause.

## Pieces

| | |
|---|---|
| `core/` | what they say and how Zirah acts on it. No Qt, no Bluetooth: `apple` (L2CAP 0x1001), `galaxy` (RFCOMM), `plain` (standard Bluetooth), `advert` (the case's broadcast), `models`, `rules` (wearing, the lid, low batteries) |
| `service/` | `zirah-earbuds` (`/usr/libexec`, user unit, D-Bus `org.zirah.Earbuds`, AppArmor): BlueZ, the music apps, the cards. Answers the desktop and Control Panel only. Started by the desktop when a paired device is earbuds or headphones; never otherwise |
| `mic/` | `zirah-earbuds-mic`: AirPods' microphone (AAC-ELD) as one of the computer's, decoded behind walls of its own by Fraunhofer's library from the "aac" add-on (loaded while running; nothing non-free to build). **MIT, not GPL** (`mic/LICENSE.mit`, the user's choice of 21 Dec 2026): nothing under the GPL may be linked into it |
| `client/` | the QML singleton `Earbuds`, for both programs |
| `src/controlpanel/Buds*.qml` | Control Panel › Bluetooth › your earbuds, and the window "Connect AirPods" |
| `src/shell/earbudcards.*`, `Earbud*.qml` | the cards, Quick settings' part; the top bar's sign is in `src/ui/barmodel.js` |
| `src/ui/Earbud*.qml` | Zirah's own drawings of earbuds, headsets and cases (never a maker's outline) |

## What it trusts

Everything that comes over the air is read by `core/` with bounds checked, and
tried with random bytes in `tests/unit.cpp`. The microphone's sound is decoded
in a process that can reach nothing but its own pipe and PipeWire. The service
checks who calls it as the phone link does; the desktop checks that the service
is the real one.

Two things stay out, after the legal check of 21 December 2026. Zirah takes no
part in Apple's own switching between Apple devices: that would mean the
computer saying it's from Apple (a Mac) to every Bluetooth device, so the
AirPods are moved by hand. And nothing in the image reads AAC or AAC-ELD: the
good microphone and AAC music come with the "aac" add-on (Fraunhofer's
`libfdk-aac2t64`, Debian non-free, no patent rights given), and without it the
AirPods' microphone works in headset mode like any other headphones'.

## Tests

`scripts/dev.sh tests earbuds earbuds-core earbuds-voice`. `earbuds-voice` needs
`libfdk-aac.so.2` (the add-on's library; `LD_LIBRARY_PATH` to a folder with it)
and says SKIPPED without it. `tests/service.cpp`
plays a whole BlueZ with AirPods, Galaxy Buds and no-name buds on a private
bus. QEMU has no Bluetooth, so real ones are tried on a real computer.
`ZIRAH_EARBUDS_SAMPLE=FILE` ({"status": …, "cards": […]}) shows made-up
earbuds in Control Panel and the desktop, for pictures.

## Conversation Awareness

The AirPods only say that the wearer speaks (1, 2), stopped (3), is on the way
back (4 to 7) and is back to normal (8, 9); the computer turns the music down
itself, to about a third, and back when they stop. If they say nothing more
for 30 seconds after speaking, it comes back anyway. A volume the person
changed meanwhile stays as they set it.

## Finding faults with real ones

The service writes to its log what the AirPods say and are told, and what it
does to the volume, when started with `ZIRAH_EARBUDS_DEBUG=1`. Their names,
serial numbers, keys and the addresses of other devices are never written:
only those packets' numbers and sizes (`AppleTalk::shown`).

```sh
mkdir -p ~/.config/systemd/user/zirah-earbuds.service.d
printf '[Service]\nEnvironment=ZIRAH_EARBUDS_DEBUG=1\n' > ~/.config/systemd/user/zirah-earbuds.service.d/debug.conf
systemctl --user daemon-reload && systemctl --user restart zirah-earbuds
journalctl --user -u zirah-earbuds -f
```

Delete `debug.conf` (and reload) to stop it.

The protocols were learnt from librepods, GalaxyBudsClient, auris and pods
(`CREDITS.md`); the code is Zirah's own.
