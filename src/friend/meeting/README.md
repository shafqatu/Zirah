# Zirah's meeting point

When a friend helps from another home, the two computers first have to find each
other. They do it here: one of them gets a number, the other one comes with that
number, and each leaves three short sealed notes for the other. Then they talk
straight to each other, and the meeting point has no part in it any more. It
never sees the code's pictures, the screen, a name or a message
([CONTRACT.md](../CONTRACT.md), "The way between two homes").

Zirah 0.9.9 and older use Magic Wormhole's public server for this. That works
between two Zirah computers. It doesn't work from the help page in a browser: that
server has no certificate (`ws://` only), and a browser lets a page with a lock
speak only to servers with one. So the page needs a meeting point of our own, and
this is it, at `wss://meet.zirah.org/v1` on Cloudflare's Workers. Zirah computers
use it from the release in which `kMeeting` (`src/friend/settings.h`) is that
address ("On Cloudflare", step 5).

| File | What it is |
|---|---|
| `meeting.js` | The rules, all of them, without any server around them: numbers, notes, limits, everything gone after eleven minutes |
| `worker.js`, `wrangler.toml` | Its coat for Cloudflare's Workers: nothing to look after, close to whoever asks |
| `serve.mjs` | Its coat for any computer with Node 22 or newer: for trying it, and for whoever wants to run it themselves |
| `check.mjs` | Tries one, from any computer with Node 22 or newer: a whole meeting and its doors |

It speaks the protocol of Magic Wormhole's server as far as Zirah needs it, so
Zirah 0.9.4 and newer can use it too, with its address set by hand (0.9.3 doesn't
put the number in the address, and finds only those near it). Two things are its
own: it answers at once when nobody has the number (the public server says nothing,
and Zirah waits), and a number says in which of nine places in the world its
mailbox is, so that two people near each other wait for nothing (`regionOf`). An
address that begins with `wss://` is therefore asked with `?n=NUMBER`.

## What it keeps

For at most eleven minutes, or until both have left: the number, two random names
of ten letters, and the sealed notes. It counts how often one home (an address, or
a /64 of IPv6) asks, in memory only. Nothing is logged: `observability` is off in
`wrangler.toml`, and the code writes nothing down. The company whose computers it
runs on sees the internet addresses, as with every website.

## Limits

One home: 20 connections at a time, 30 new numbers and 20 tries at a number in ten
minutes (a code has 16 million picture triples and dies with the first wrong one),
40 messages on one connection. On Cloudflare also 40 knocks a minute at the door.

## On Cloudflare

The free plan is enough for a long time. On 19 December 2026 it allowed 100,000
requests a day and a visit costs about 15 of them, so by our own estimate roughly 6,000 visits a day.
Above that it says no until midnight (UTC), and nothing is billed. Look at the
[prices](https://developers.cloudflare.com/durable-objects/platform/pricing/) again
before relying on it.

zirah.org is already in Zirah's Cloudflare account, so the meeting point gets a
name of its own there: `meet.zirah.org`. `deploy` adds it to the zone and Cloudflare
makes its certificate (`routes` in `wrangler.toml`). There is no workers.dev
address, which would carry the account's own name, and with a name of our own the
meeting point can move one day without a new Zirah. Once, on the Mac, in this
folder (`src/friend/meeting`):

1. A second factor for the account, if it has none yet: dash.cloudflare.com ›
   My Profile › Authentication › Two-Factor Authentication (an app or a security
   key). Keep the recovery codes somewhere safe.
2. `npx wrangler@4 login`: it opens the browser, you sign in there yourself and
   allow Wrangler. Nothing is pasted anywhere.
3. `npx wrangler@4 deploy`: it puts up `worker.js` with `meeting.js`, makes the
   storage for its nine places, and lists `meet.zirah.org (custom domain)` at the end.
   If it says that the name is taken, the zone has a DNS record called `meet`
   already: delete it (DNS › Records) and deploy again. A new certificate can take
   a few minutes.
   `npx wrangler@4 logout` afterwards takes Wrangler's key off the Mac again.
4. Try it from the Mac:

       node check.mjs

   It does what two Zirah computers do at `wss://meet.zirah.org/v1`: one makes a
   number, the other comes with it, each gets the other's note, both leave, and then
   nobody has the number. It also knocks as the help page (https://zirah.org gets
   in) and as some other site (it doesn't). "All well" at the end, or what is wrong.
   It takes about a dozen of the day's requests and leaves nothing behind.
   If a knock is answered by Cloudflare instead of by the meeting point, a
   protection of the zone (Bot Fight Mode, the Browser Integrity Check) stands in
   front of it: Zirah's computers can't pass such checks, so it must let them
   through.
5. Zirah computers start using it only in the release that carries the commit
   "Help between two homes: Zirah's own meeting point at meet.zirah.org": `kMeeting`
   and `kPage` in `src/friend/settings.h`, `MEETING` in `website/help/where.js`
   (the page's Content-Security-Policy follows it) and `--help-page` in
   `.github/workflows/website.yml`, which publishes https://zirah.org/help.html. Until
   then only `check.mjs` uses it, and whoever sets it by hand (Control Panel ›
   Sharing › Help from a friend › Meeting point, `wss://meet.zirah.org/v1`, on both
   computers). From then on it has to stay up as long as a release with it is in
   use: a computer with it and one with Magic Wormhole's server (0.9.9 and older)
   find each other only on the same network.

Workers & Pages › zirah-meeting › Metrics shows how many requests it gets a day.
Nothing more about the visitors is written down anywhere.

**Closing it for a while:** words in `CLOSED` in `wrangler.toml`, such as
`CLOSED = "Closed for repairs until Monday"`, and `npx wrangler@4 deploy` again.
Every computer and the page is told at once and nobody gets in (the window says
"The meeting point says no just now"). `CLOSED = ""` and one more deploy open it
again. Change it here and not in Cloudflare's dashboard: each deploy puts back
what `wrangler.toml` says. Every page that may ask has to be in `PAGES`.

## On a computer of our own

    node serve.mjs 127.0.0.1:4000 --behind --page https://zirah.org

behind a web server with a certificate that passes `/v1` on as a WebSocket and sets
`X-Forwarded-For` (with Caddy: `meet.example.org { reverse_proxy 127.0.0.1:4000 }`).
One small machine is plenty; people far from it wait a little longer.

## Try it

    node ../tests/meeting.mjs       the rules, and serve.mjs with the page's side of it
    node ../tests/worker.mjs        the coat for Cloudflare, with stand-ins for its parts
    node serve.mjs 4000 --page https://zirah.org
    node check.mjs ws://127.0.0.1:4000/v1     a whole meeting with that one, from outside

and by hand: `node serve.mjs 4000 --folder SITE` (the site, made with
`--help-page`) serves the help page and the meeting point at http://localhost:4000,
for a Zirah whose meeting point is set to `ws://THIS-COMPUTER:4000/v1` (Control
Panel › Sharing › Help from a friend › Meeting point).
