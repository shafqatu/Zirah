// SPDX-License-Identifier: GPL-3.0-or-later
// The two places the help page talks to, and nobody else. To change the meeting
// point, change it here: website/build.py reads MEETING from this line and puts
// it into the page's Content-Security-Policy, so the two can't differ.

// Where two homes meet: Magic Wormhole's mailbox server (from Debian's
// magic-wormhole). It has no wss:// address, and a page that was served over
// https may not open ws:// ones: until this is a wss:// address, such as a
// meeting point of our own (src/friend/meeting/README.md), the published page
// can only say so. It has to be the same as kMeeting in src/friend/settings.h.
export const MEETING = "ws://relay.magic-wormhole.io:4000/v1";

// Which address this computer has on the internet: a STUN server, host:port
// ("" asks nobody: then it works on the same network only).
export const FINDER = "stun.cloudflare.com:3478";

// Can a page that came by `page` ("https:") open this address? Browsers don't let
// a locked page use an open line.
export function reachable(address, page) {
  let u;
  try { u = new URL(address); } catch { return false; }
  if (u.username || u.password || u.hash || u.search || !u.host || address.length > 200) return false;
  return u.protocol === "wss:" || (u.protocol === "ws:" && page !== "https:");
}
