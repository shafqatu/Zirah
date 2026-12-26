// SPDX-License-Identifier: GPL-3.0-or-later
// The two places the help page talks to, and nobody else. To change the meeting
// point, change it here: website/build.py reads MEETING from this line and puts
// it into the page's Content-Security-Policy, so the two can't differ.

// Where two homes meet: Zirah's own meeting point (src/friend/meeting/), on
// Cloudflare's Workers. A page that was served over https may open only wss://
// addresses, which Magic Wormhole's public server (Zirah 0.9.9 and older) has
// none of. It has to be the same as kMeeting in src/friend/settings.h.
export const MEETING = "wss://meet.zirah.org/v1";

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
