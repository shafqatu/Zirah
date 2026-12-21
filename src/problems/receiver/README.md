# Zirah report receiver

This small web server takes in Zirah's bug and crash reports, at
`https://reports.zirah.org`. A Zirah computer sends a report only after the
person says yes, and it cleans the report before sending. The project owner
reads the reports on a private page, after a password and a 6-digit code.

It is one file, `receiver.mjs`. It needs Node 20 or newer and nothing else:
no packages and no build step.

## What is kept, and for how long

- **Reports:** each report is one JSON file in `data/reports/`. It holds the
  fields the computer sent, the time it arrived (to the minute), its group and
  its state (sent, read, fixed). A report is deleted **90 days** after it
  arrived. It goes sooner if the person deletes it from their computer, or if
  the owner deletes it.
- **Delete keys:** only a SHA-256 hash of each key is kept, never the key.
- **IP addresses:** never written to disk or to the log. To stop floods, the
  server keeps a count per address in memory, as an HMAC of the address with a
  random salt. Both the salt and the counts are thrown away every hour.
- **Sign-ins:** sessions live in memory only and end after 12 hours, on sign-out,
  or when the server restarts.
- **Logs:** the server keeps no access log. It prints only when it starts, how
  many old reports it removed, and the kind of any internal error (no addresses,
  no report text).

**The host's own logs:** your hosting service or proxy may log every request,
with the visitor's IP address. Turn those access logs off. If you can't, find
out how long they are kept. **The privacy page must say which it is**, for
example: "The host keeps request logs with IP addresses for 7 days."

## Set up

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
leaves it and `data/` out).

## Settings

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

## Run it

```sh
node receiver.mjs
```

### Behind HTTPS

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

## The private page

Open `https://reports.zirah.org/`. Sign in with the password, then the 6-digit
code. After 10 wrong tries in 15 minutes from one address, that address waits;
after 50 from everywhere together, everyone waits.
Each code works once.

The page lists groups of reports: the same app, signal and first three frames
for crashes, or the same app and kind of problem. You can filter by app and
state. Open a group or one report to mark it read, mark it fixed in a version
such as `0.9.7`, or delete it. Zirah computers ask for these states and show
them to the person.

## For Zirah computers (API)

All JSON. No cookies, no CORS.

- `POST /v1/reports`: one report, at most 64 KB. Answers
  `201 {"number":"R-7K3F2","key":"…"}`. Bad fields get 400, too big gets 413,
  too many from one address in an hour gets 429.
- `POST /v1/status` with `{"numbers":[…]}` (at most 50): answers each number's
  state, or `gone`. More than 120 questions from one address in an hour get 429.
- `DELETE /v1/reports/R-7K3F2` with `Authorization: Key <key>`: answers 204.
  A wrong key and an unknown number get the same 404.

## Tests

```sh
node --test src/problems/receiver/
```
