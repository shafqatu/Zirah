#pragma once
// The camera at the Strict level (the user's choice, 6 Dec 2026: "Block only at
// Strict"). Debian's 6.12 kernel can't hold a program's open of /dev/video*
// for a question (fanotify sends no permission events for device files), so:
//
//   Standard: cameras are the signed-in person's (systemd's uaccess ACL), as
//             usual; programs that open them themselves work, and the top bar's
//             light names them.
//   Strict:   the camera devices (video4linux, media) belong to the group
//             zirah-camera with no ACL for anyone, and only PipeWire and
//             WirePlumber run with that group (setgid, mkosi.postinst.chroot).
//             Every camera use then goes through PipeWire, where WirePlumber's
//             Zirah hook asks (the second door); direct opens (ffmpeg, a Linux
//             box's program) are refused.
//
// Applied live: a udev rule in /run (71-zirah-camera-strict.rules, after
// systemd's 70-uaccess and before 73-seat-late, which hands out the ACL), the
// ACLs taken off, and the devices re-triggered. No restart.
//
// Which PipeWire: setgid PipeWire would hand the group to any copy the person
// starts (with their own config, or none of WirePlumber's checks), so at Strict
// every signed-in person's PipeWire and WirePlumber run instead as the
// system-started zirah-pipewire@UID / zirah-wireplumber@UID services: as the
// person, but with zirah-camera as primary group, a fixed environment and no
// configuration from their home. Their own user units are masked meanwhile
// (/run/systemd/user), and user@.service wants the Strict ones for anyone who
// signs in later. Switching costs one short gap in sound.
#include <QString>

namespace camerastrict
{
// Returns false (and leaves things as they are) when the group isn't there
bool apply(bool strict);
// The card's answer for the camera stream `node` of user `uid`, written into
// that user's PipeWire as root (the only writer WirePlumber accepts at Strict)
void answer(unsigned uid, const QString &node, bool allow);
// A user signed in or out: their PipeWire follows the level (Strict: the system-started one)
void userSession(unsigned uid, bool strict);
}
