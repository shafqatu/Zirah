# Ferrix's meeting point

When a friend helps from another home, the two computers first have to find each
other. They do it here: one of them gets a number, the other one comes with that
number, and each leaves three short sealed notes for the other. Then they talk
straight to each other, and the meeting point has no part in it any more. It
never sees the code's pictures, the screen, a name or a message
([CONTRACT.md](../CONTRACT.md), "The way between two homes").

Until now Ferrix uses Magic Wormhole's public server for this. That works between
two Ferrix computers. It doesn't work from the help page in a browser: that server
has no certificate (`ws://` only), and a browser lets a page with a lock speak only
to servers with one. So the page needs a meeting point of our own.

| File | What it is |
|---|---|
| `meeting.js` | The rules, all of them, without any server around them: numbers, notes, limits, everything gone after eleven minutes |
| `worker.js`, `wrangler.toml` | Its coat for Cloudflare's Workers: nothing to look after, close to whoever asks |
| `serve.mjs` | Its coat for any computer with Node 22 or newer: for trying it, and for whoever wants to run it themselves |

It speaks the protocol of Magic Wormhole's server as far as Ferrix needs it, so
Ferrix 0.9.3 can use it too. Two things are its own: it answers at once when nobody
has the number (the public server says nothing, and Ferrix waits), and a number
says in which of nine places in the world its mailbox is, so that two people near
each other wait for nothing (`regionOf`). An address that begins with `wss://` is
therefore asked with `?n=NUMBER`.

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

Once, with an account of Ferrix's own:

1. Make the account at cloudflare.com and turn on a second factor (My Profile ›
   Authentication). No domain is needed.
   Then choose NAME, the account's part of the address: Workers & Pages › Your
   subdomain › Change. Everybody sees it and every Ferrix of that release carries
   it, so nothing personal, and it can't change while such a release is in use.
2. In this folder: `npx wrangler@4 login`, then `npx wrangler@4 deploy`. It answers
   with the address, such as `https://ferrix-meeting.NAME.workers.dev`.
3. Try it (below) before anything uses it.
4. Put `wss://ferrix-meeting.NAME.workers.dev/v1` into **both** `kMeeting`
   (`src/friend/settings.h`) and `MEETING` (`website/help/where.js`), and the page's
   address into `kPage` (`src/friend/settings.h`). The same for both, or the two
   don't find each other.
5. `python3 website/build.py --help-page`, and the same flag in
   `.github/workflows/website.yml`, publishes the page.

A domain of our own in front (`meet.…`) is better if there ever is one: then the
meeting point can move without a new Ferrix. Ferrix computers with the old address
find only each other, so the address must stay up as long as a release with it is
in use.

`CLOSED = "…"` in `wrangler.toml` closes it for a while: everybody is told at once.
Every page that may ask has to be in `PAGES`.

## On a computer of our own

    node serve.mjs 127.0.0.1:4000 --behind --page https://shafqatu.github.io

behind a web server with a certificate that passes `/v1` on as a WebSocket and sets
`X-Forwarded-For` (with Caddy: `meet.example.org { reverse_proxy 127.0.0.1:4000 }`).
One small machine is plenty; people far from it wait a little longer.

## Try it

    node ../tests/meeting.mjs       the rules, and serve.mjs with the page's side of it
    node ../tests/worker.mjs        the coat for Cloudflare, with stand-ins for its parts

and by hand: `node serve.mjs 4000 --folder SITE` (the site, made with
`--help-page`) serves the help page and the meeting point at http://localhost:4000,
for a Ferrix whose meeting point is set to `ws://THIS-COMPUTER:4000/v1` (Control
Panel › Security Center › Help between two homes).
