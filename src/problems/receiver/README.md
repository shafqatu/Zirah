# Zirah report receiver

This takes in Zirah's bug and crash reports, at `https://reports.zirah.org`. A
Zirah computer sends a report only after the person says yes, and it cleans the
report before sending. The project owner reads the reports on a private page.

It runs two ways, from the same rules, and Zirah computers can't tell them apart:
on any computer with Node 20 or newer, or on Cloudflare's Workers (free). No
packages and no build step.

| File | What it is |
|---|---|
| `rules.mjs` | The rules, with no server around them: what a report may hold, the limits, groups, states, numbers, delete keys, the 90-day rule, flood counting by hourly HMAC |
| `pages.mjs` | The reading page's HTML, escaped throughout |
| `receiver.mjs` | The coat for any computer with Node: one JSON file per report, sign-in with a password and a 6-digit code |
| `worker.js`, `wrangler.toml` | The coat for Cloudflare's Workers: a Durable Object with SQLite, the reading page behind Cloudflare Access |
| `access.mjs` | On Cloudflare: checks Access's signed token itself |
| `try.mjs` | Tries a receiver the way a Zirah computer uses it |
| `*.test.mjs`, `stand-ins.mjs` | The tests, and stand-ins for Cloudflare's parts |

## What is kept, and for how long

- **Reports:** each report holds the fields the computer sent, the time it
  arrived (to the minute), its group and its state (sent, read, fixed). A report
  is deleted **90 days** after it arrived. It goes sooner if the person deletes
  it from their computer, or if the owner deletes it. At most 10,000 are kept;
  past that, new ones are refused with 503 until some go.
- **Checks of a computer** (Zirah Doctor's "Will Zirah work on this computer?",
  from the install stick) are reports of kind `check` and follow the same rules.
  With the second tick they also ask for a **row on the public list of
  computers** (below).
- **Rows for the public list:** kept apart from the reports (a table of their
  own on Cloudflare, `computers/R-….json` in the Node coat), never in a
  report's text, and holding only what the list shows: the month the check came,
  the maker, model, processor, graphics and Wi-Fi chip, Zirah's version and
  architecture, and the verdict for each part. Beside that only the row's state
  (`waiting`, `shown`, `left-out`), the report's number and its key's hash. A row
  waits until the owner shows it or leaves it out on the reading page. A row that
  isn't shown goes when its report goes: deleted with its key, by the owner, or
  after the 90 days. **A shown row stays until it is removed with the report's
  key, even after the report itself is gone** (so it keeps the key's hash), or
  until the owner leaves it out. The reports' own rules (90 days, and 30 days
  for one that waits on the computer) do not change.
- **Delete keys:** only a SHA-256 hash of each key is kept, never the key.
- **IP addresses:** never written to disk or to the log. To stop floods, the
  receiver keeps a count per address in memory, as an HMAC of the address with a
  random salt. Both the salt and the counts are thrown away every hour.
- **Logs:** the receiver keeps no access log. It prints only when it starts, how
  many old reports it removed, and the kind of any internal error (no addresses,
  no report text).

**The host's own logs:** your hosting service or proxy may log every request,
with the visitor's IP address. Turn those access logs off. If you can't, find
out how long they are kept. **The privacy page must say which it is**, for
example: "The host keeps request logs with IP addresses for 7 days." On
Cloudflare, see "What the privacy page says" below.

## For Zirah computers (API)

All JSON. No cookies, and no CORS but for the public list. Both coats answer
exactly this.

- `POST /v1/reports`: one report, at most 64 KB. Answers
  `201 {"number":"R-7K3F2","key":"…"}`. Bad fields get 400, too big gets 413,
  too many from one address in an hour gets 429, a full receiver 503. The
  kinds are `crash`, `problem` and `check` (`src/problems/CONTRACT.md`). A check
  comes from `org.zirah.Doctor`, only with `sentBy: "person"`, has no
  `problemKind`, `signal` or `frames`, and has a `check` object, checked
  strictly: `computer` (`maker`, `model`, `cpu`, `wifi` of up to 80 characters,
  `memory` and `chassis` of up to 40, `gpu` at most three names of up to 80, all
  one line), `parts` (only the 14 parts `wifi bluetooth speakers mic camera
  graphics touchpad keys sleep battery fingerprint disk secureboot printers`,
  each `works`, `step`, `notyet`, `nothere` or `untried`), `steps` (at most 14,
  like `addon:nvidia`, `^[a-z0-9:+._-]{1,40}$`) and `list` (true or false).
  Checks group by maker and model (in any capitals and spacing).
- `POST /v1/status` with `{"numbers":[…]}` (at most 50): answers each number's
  state, or `gone`. More than 120 questions from one address in an hour get 429.
- `DELETE /v1/reports/R-7K3F2` with `Authorization: Key <key>`: answers 204.
  A wrong key and an unknown number get the same 404. It removes the report's
  row on the list too, and also works for a shown row whose report is gone.
- `GET /v1/computers`, the **public list of computers**, for
  `https://zirah.org/computers.html`: `{"format":1,"computers":[…]}`, the shown
  rows only, newest month first, at most 2000, without their numbers. Each
  is `{made, maker, model, cpu, gpu: […], wifi, zirah, arch, parts: {key: verdict}}`.
  It answers with `Cache-Control: public, max-age=300` and
  `Access-Control-Allow-Origin: https://zirah.org`. **This is the only answer with
  CORS**, and the origin is always that one, never the one a visitor names (the
  site has no other address). It is a simple GET, so there is no preflight;
  `OPTIONS` gets 404 like every other path. On Cloudflare it goes through the
  same door as questions (30 a minute from one home); the Node coat counts it as
  120 an hour, apart from status questions. The object keeps the list in memory
  until a row changes.

Zirah treats 429 and 5xx as "busy" and tries again later; any other 4xx marks
the report as refused for good.

## Try it

After putting a receiver up, from any computer with Node:

```sh
node src/problems/receiver/try.mjs https://reports.zirah.org
```

It sends a test report, asks its state, deletes it with its key and asks
again. It sends a test check that asks for a row on the list (a waiting row,
never public), deletes it and its row with its key, and reads the public list
as zirah.org does (its CORS and caching headers). Then it opens the reading page
without signing in, where Cloudflare Access must ask for a sign-in. Every line should start with `ok`. For a receiver
on your own machine: `node try.mjs http://127.0.0.1:8080`.

## On a computer of your own (receiver.mjs)

### Set up

```sh
cd src/problems/receiver
node receiver.mjs setup
```

Setup asks for the reader password. Leave it empty and it makes a strong one
and shows it once. It stores only a scrypt hash of the password. It then makes
the secret for the 6-digit codes and prints an `otpauth://` link. Turn the link
into a QR code for your authenticator app, or type the secret in by hand.
Everything goes into `config.json` next to `receiver.mjs`, readable only by you.
Never commit `config.json`, because it holds the code secret (`.gitignore` here
leaves it and `data/` out). Reports are files in `data/reports/`.

### Settings

`config.json` holds these. An environment variable, when set, wins over the
file. This is handy on hosts where you can't keep files.

| Setting              | Environment variable    | Default                     |
|----------------------|-------------------------|-----------------------------|
| `port`               | `PORT`                  | `8080`                      |
| `dataDir`            | `REPORTS_DATA_DIR`      | `./data` (next to the file) |
| `readerPasswordHash` | `REPORTS_PASSWORD_HASH` | none, required              |
| `totpSecret`         | `REPORTS_TOTP_SECRET`   | none, required              |
| `publicUrl`          | `REPORTS_PUBLIC_URL`    | `https://reports.zirah.org` |
| `trustProxy`         | `REPORTS_TRUST_PROXY`   | `false`                     |

### Run it

```sh
node receiver.mjs
```

The server itself speaks plain HTTP. Put it behind something that does HTTPS:
your host's built-in HTTPS, or a reverse proxy such as Caddy or nginx with a
certificate for `reports.zirah.org`.

- Keep `publicUrl` on `https://…`. The sign-in cookie is then marked `Secure`.
  Use an `http://` address only for testing on your own machine.
- Turn the proxy's access log off. In nginx that is `access_log off;`. Caddy
  writes no access log unless you add a `log` line.
- Set `trustProxy` to `true` only when a proxy in front sets
  `X-Forwarded-For` and puts the real visitor's address **first**. Many proxies
  add the address at the end, after whatever the visitor sent, and then the
  first entry can be faked. With `false`, the flood limit uses the address of
  whatever connects to the server. Behind a proxy, every visitor then shares
  one limit of 20 reports an hour.
- Put `dataDir` on a disk that survives restarts and redeploys. Many free hosts
  wipe the app's own folder on every deploy.
- The server answers `/` (the reading page) and `/v1/…` (for Zirah
  computers). Send both to it.

### The private page

Open `https://reports.zirah.org/`. Sign in with the password, then the 6-digit
code. After 10 wrong tries in 15 minutes from one address, that address waits;
after 50 from everywhere together, everyone waits. Each code works once.
Sessions live in memory only and end after 12 hours, on sign-out, or when the
server restarts.

The page lists groups of reports: the same app, signal and first three frames
for crashes, or the same app and kind of problem. You can filter by app and
state. Open a group or one report to mark it read, mark it fixed in a version
such as `0.9.7`, or delete it. Zirah computers ask for these states and show
them to the person.

A check shows "This computer", its chips and each part's verdict instead of a
signal or a kind of problem. When there are rows for the public list, the top of
the page says how many wait, are shown and were left out, and links to
**Computers for the list** (`/computers`; `/read/computers` on Cloudflare). There
each waiting row has **Show** and **Leave out**, each shown row **Leave out**,
and each left-out row **Show** (POST `/computer/R-…` with the page's form token,
the same check as every other form). Look at a row before showing it: the maker
and model are what the computer says about itself. A row whose report is gone
says so; leaving it out then deletes it. Deleting a report here leaves its row
on the list if it is shown.

## On Cloudflare (worker.js)

The same receiver, with nothing to look after, on Cloudflare's free plan. What
is different:

- **The reading page is at `https://reports.zirah.org/read/`, behind
  Cloudflare Access.** The Worker has no password and no code of its own. On
  every request under `/read`, it checks Access's token (`Cf-Access-Jwt-Assertion`)
  itself: signed with RS256 by the team's key, for this application's AUD tag,
  not expired, and for an email on its own `READERS` list. Without all of that it
  shows nothing (403). It shows the page only at `reports.zirah.org` and only over
  HTTPS. It has no `workers.dev` address and no preview addresses, because
  Access stands in front of nothing else. `/v1/…` is not behind Access.
- **Downloads.** The list has a box to tick on each group, **Download selected**
  and **Download all**; a group's page has **Download this group** and a report's
  page **Download this report**. Each gives one JSON file (`/read/download?all=1`,
  `?g=<group>&r=<number>…`): the reports newest first, each with everything the
  computer sent and its state, never the delete key's hash. Downloading changes
  nothing. One file holds at most 16 MB; what doesn't fit is counted in its
  `leftOut`, so pick fewer groups then. The Node coat has the same, at `/download`.
- **Reports live in one Durable Object with SQLite** (`Reports`). Its alarm
  deletes each one 90 days (and a minute) after it came. It also clears out
  anything too old whenever the object starts. 10,000 reports of at most 64 KB
  are at most about 640 MB, well under the free plan's storage.
- **Floods** are counted in the object's memory exactly as in `receiver.mjs`
  (20 reports and 120 questions per address an hour), by HMAC with a salt that
  lives only in memory and is replaced every hour. There is also a door in front:
  Cloudflare's rate limiter (`wrangler.toml`) lets one home send at most 10
  reports and 30 questions or deletions a minute. It is told only
  HMAC(salt of this hour, address), never the address. An IPv6 home counts as
  its whole /64, so it can't step around the limit by changing addresses. One
  difference: Cloudflare lets an idle object sleep after a minute or two without
  requests, and its memory, the hourly counts with it, goes. The door, the
  10,000 limit and the 90 days still hold.
- **Nothing about the senders is logged:** `[observability] enabled = false`.

### Why no 6-digit code on Cloudflare

The Node coat needs its password and code because nothing stands in front of
it. On Cloudflare, Access does the sign-in, and a code of the Worker's own would
add little:

- Access already asks for two steps if you set it up as below. The Cloudflare
  account has its own second factor. Signing in to the reading page takes the
  one-time PIN that Access sends to your mailbox, and the mailbox has its own
  password and second factor. Or you sign in with GitHub, with GitHub's second
  factor. A code behind that would only stop someone who already controls your
  mailbox or GitHub account. That person would also have to pass the Worker's
  own check of the token and be on `READERS`.
- The code's secret would have to be a Worker secret in the same Cloudflare
  account. Whoever takes over that account can read the reports anyway, by
  deploying code that reads the object. A code doesn't stop them; the account's
  second factor does.
- It would need sessions and a record of used codes in the object. Memory is
  lost each time the object sleeps, so you would type codes over and over.
  Storage keeps a history (see the privacy points below).
- A mistake in the Access policy, such as letting "everyone with an email" in,
  is caught by the Worker's `READERS` list, which a code wouldn't add to.

So: Access, plus the Worker's own check of Access's token, plus `READERS`.

### Putting it up

You do this once, in the dashboard and on the Mac. Nothing here needs a
password or token in the repo.

1. **A second factor on the Cloudflare account.** In the dashboard
   (dash.cloudflare.com), go to your profile › Authentication › Two-Factor
   Authentication. Add a security key or an authenticator app. Keep the backup
   codes offline.
2. **Zero Trust and its team name.** In the dashboard, open Zero Trust. Choose a
   team name: it becomes `TEAM.cloudflareaccess.com` and shows on the sign-in
   page, so nothing personal (for example `zirah`). Choose the **Free** plan.
3. **How you sign in.** Zero Trust › Settings › Authentication › Login methods.
   One-time PIN is there from the start: Access emails you a code. Keep it only
   if your mailbox has its own second factor. For more, add GitHub as a login
   method, with a second factor on your GitHub account, and require it in step 4.
4. **An Access application for the reading page only.** Zero Trust › Access ›
   Applications › Add an application › Self-hosted.
   - Name: `Zirah reports`. Session duration: 12 hours.
   - Domain: subdomain `reports`, domain `zirah.org`, path `read`. Only that:
     never the whole of `reports.zirah.org`, because Zirah computers must reach
     `/v1/` without a sign-in.
   - Policy: name `Only the keeper`, action **Allow**, Include › **Emails** ›
     type your own email address. Nothing else: not "Everyone", not "Emails
     ending in". With GitHub from step 3, also add Require › Login Methods ›
     GitHub.
   - Save. The email lives only in the dashboard: never write it into the repo.
5. **Copy the AUD tag.** Open the application again (Configure). Under
   Overview / Basic information, copy the **Application Audience (AUD) Tag**.
6. **Put the team name and the tag into `wrangler.toml`.** Set `ACCESS_TEAM` to
   the team name alone (`zirah`, not the whole address), and `ACCESS_AUD` to the
   tag. Neither is a secret: the team name is in the sign-in address, the tag in
   every token Access hands out. They may be committed.
   **`JURISDICTION = "eu"`** keeps the object, and so every report, in the EU.
   Decide this now, before the first deploy, and never change it afterwards:
   another value makes another, empty object, and the reports in the old one
   would be left behind.
7. **Free the name.** In zirah.org's DNS, delete any record named `reports`. The
   Worker makes its own when it is deployed.
8. **Let Zirah computers through.** In zirah.org › Security › Bots, turn **Bot
   Fight Mode** off. It challenges programs that aren't browsers, a challenge
   comes back as a 403, and Zirah would mark that report as refused for good.
   On the free plan it can't be turned off for one address only. Keep the
   security level below "I'm Under Attack" for the same reason.
9. **Deploy**, on the Mac:

   ```sh
   cd src/problems/receiver
   npx wrangler@4 login
   npx wrangler@4 deploy
   npx wrangler@4 secret put READERS
   ```

   `login` opens the browser to let wrangler at your account. `deploy` puts the
   Worker up at `reports.zirah.org` and makes the object. `secret put READERS`
   asks for the reader's email: type the same one as in step 4 (several,
   separated by commas). Cloudflare keeps it encrypted; it is never in the
   repo. Until it is set, the reading page lets nobody in.
10. **Try it**: `node try.mjs` (in the same folder). It should print six `ok`
    lines. If a reading-page line says Access doesn't ask for a sign-in, look at
    step 4. If only the second one says so (`/read/group/…`), add a second
    destination to the application with the path `read/*`. If sending says
    Access is in front of `/v1/`, the application covers too much.
11. **Read**: open `https://reports.zirah.org/read/`, sign in through Access,
    and the reports are there. "Sign out" signs you out of Access.
12. **Request logs off, and check that they are.**
    - Workers & Pages › `zirah-reports` › Settings › Observability: Workers Logs
      and traces off (this is what `[observability] enabled = false` sets), no
      Logpush, no Tail Worker.
    - `npx wrangler@4 tail` shows requests live while it runs, and stores
      nothing. Don't leave it running. The Worker prints no address anyway.
    - zirah.org › Analytics & Logs: no Logpush jobs.
    - Security › Events lists requests that a security feature acted on, with
      their address. With Bot Fight Mode off and no rules for
      `reports.zirah.org`, Zirah computers' requests shouldn't land there.
    - Zero Trust › Logs › Access: your own sign-ins (your email and address),
      not the senders'.

Then switch Zirah over only as `../CONTRACT.md` says ("Switching it on"), and
only after the privacy page has passed its legal check. Zirah's address for the
receiver stays `https://reports.zirah.org`.

**Stop it** at once, without losing the reports: Workers & Pages ›
`zirah-reports` › Settings › Domains & Routes › remove `reports.zirah.org`.
Zirah computers then can't reach it and wait. `npx wrangler@4 delete` removes the
Worker itself; it may take the object, and the reports, with it.

### What the free plan allows

As far as known when this was written (not checked online, so check the
current prices before relying on any of it): 100,000 requests a day, 10 ms of
computing per request, and Durable Objects with SQLite only, 5 GB of storage per
account, 100,000 rows written and 5 million read a day. Rate limiting is
included.

A report costs one request and about five rows written (the row, its three
indexes, the count). A status question costs one request and one row read per
number. Each Zirah computer that has sent something asks once a day. The reading
page lets SQLite do the counting. It shows at most the newest 500 groups, or 500
reports of a group, and says when there are more. When a day's allowance is used
up, Cloudflare refuses until midnight UTC, nothing is billed, and Zirah computers
wait and send later. What Cloudflare answers then is to check with `try.mjs`
on a day the limit is reached: if it is a 4xx other than 429, Zirah would mark
those reports refused for good instead of waiting.

### What the privacy page says (for the legal check)

The privacy page in Zirah (`src/problems/shared/ReportsPrivacy.qml`; only the
keeper's name and contact come from `privacy.json`) and the website's
(`website/privacy.html`, "Problem reports") were rewritten for Cloudflare on
26 December 2026, in wording the user approved. Where the reports are kept is
written into Zirah's sentences themselves, so it is translated with them. How
each point is covered:

- **Cloudflare sees every sender's internet address.** Every report, status
  question and deletion goes through Cloudflare's network. HTTPS ends there, so
  Cloudflare sees the address, the time and the request itself. Zirah's own code
  keeps no address (see above). The website says Cloudflare keeps what it needs
  to run and protect its network under its privacy policy, and links to it: the
  policy gives no number of days.
- **Who and where.** Cloudflare, Inc. stores them for us, as processor, in the
  EU (`JURISDICTION = "eu"`). The website adds that a report first reaches the
  Cloudflare data centre nearest the sender, which may be outside the EU.
  Transfers: Cloudflare is certified under the EU-U.S. Data Privacy Framework;
  the website adds the standard contractual clauses in Cloudflare's DPA should
  that end.
- **Deleted, and gone for good.** "90 days, … then 30 more days in Cloudflare's
  backups": SQLite in a Durable Object keeps 30 days of history for
  point-in-time recovery. The website says the same holds for a report deleted
  when asked.
- **The address code.** "A scrambled code of it lives one hour" stays true: in
  the object's memory at most an hour, and in Cloudflare's rate limiter for its
  one-minute window (the website: the rate limit is told only that code).
- **"Kept safe".** "Only the keeper can open the reading page, with a one-time
  code sent to a mailbox with its own second step." This is true only with
  step 3 as written (Cloudflare Access's one-time code, to a mailbox with a
  second factor).
- **A check of a computer, and the public list** (added 28 December 2026, a
  DRAFT for the lawyer, English only for now): the privacy pages say what a
  check holds, that it goes only with Send, what a row on the list holds and
  never holds, that it needs a second yes, that it is looked at before it goes
  up, and that it stays until removed with the report's number (the key on the
  computer that sent it). The website's list page reads `GET /v1/computers` from
  the visitor's browser: that is the website's doing, so `website/privacy.html`
  says it under "This website".
- **What's in them** (changed 27 December 2026, wording the user approved): a
  report sent by hand may also hold how much memory an app used when Linux
  stopped it for that, or a line of the log the person picked with up to five
  of the same program's lines either side (both from Console, never sent by
  themselves). "Never in a report" now says "the contents of memory", and
  "Never sent by itself: apps from the Store, boxes or Windows" is a line of
  its own: a person can still send a report about such an app by hand.
- The keeper's own sign-ins are logged by Cloudflare Zero Trust (their email and
  address). This is about the keeper, not the senders, but the keeper should know.

Checked on 26 December 2026, before switching it on for 0.9.10: Cloudflare,
Inc. is active on the Data Privacy Framework list (EU-U.S., the UK extension and
Swiss-U.S.); Cloudflare's DPA is part of the Self-Serve Subscription Agreement,
free plans included, with the EU's standard contractual clauses; the object is
in the "eu" jurisdiction (`JURISDICTION` above, `reportsObject()` in `worker.js`),
and SQLite-backed Durable Objects keep 30 days of point-in-time recovery. Still
open, the user's call: whether an EU representative (GDPR article 27) is needed
(the comment at the top of `website/privacy.html`). If any of these changes,
change both pages, Zirah's in all 34 languages.

## Tests

```sh
node --test src/problems/receiver/
```

Plain Node (22.15 or newer for the Cloudflare tests: they use Node's own SQLite
as a stand-in for the object's). Nothing to download, and no network: the
Cloudflare parts are played by `stand-ins.mjs`, with a key pair for Access
made in the test. What they can't show is Cloudflare itself. That is what
`try.mjs` is for, once it is up.
