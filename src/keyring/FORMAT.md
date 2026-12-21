# Zirah keyring: file format and design

The keyring keeps app secrets (Mail's passwords and tokens) and the Passwords
app's website logins, verification-code seeds and secure notes. Everything is
encrypted at rest under the login password, and nothing ever leaves the
computer except as an export file encrypted with a passphrase the person
chooses. There is no network code, no sync and no plaintext export.

## Pieces

| Piece | Where | What it does |
|---|---|---|
| `zirah-keyring --daemon` | `/usr/libexec/zirah/`, systemd user service | Secret Service (`org.freedesktop.secrets`) and `org.zirah.Keyring` on the session bus; holds the keys |
| `zirah-keyring-prompt` | `/usr/libexec/zirah/` | One prompt (layer-shell overlay, desktop theme), started by the daemon with a private socket |
| `pam_zirah_keyring.so` | `/usr/lib/<arch>/security/` | Hands the login password to the keyring at login; follows password changes |
| `zirah-keyring --pam-helper` | (same binary) | Run by the PAM module as the user; passes the password over the connection the module opened as root |
| `libzirah-keyring-client` (static) | `src/keyring/client` | What the Passwords app and the Firefox bridge link |

## Collections and keys

Files live in `~/.local/share/zirah/keyring/` (always `$HOME/.local/share`,
because PAM's helper knows only `HOME`), folder 0700, files 0600, written to
a temporary file, fsynced, renamed over the old one, and the folder fsynced.
`.lock` serialises writers (the daemon, and the PAM helper when it changes the
password with no daemon running).

| File | Collection | Opened |
|---|---|---|
| `login.keyring` | `login`, alias `default`: app secrets | at login, for the whole session |
| `passwords.keyring` | `passwords`: the Passwords app's items | list at login; secrets only after the re-ask, for 5 minutes |
| `c<hex>.keyring` | collections apps create (Secret Service `CreateCollection`) | with `login` |
| `aliases.json` | alias → collection id (`{"default": "login"}`) | not secret; `passwords` can't be aliased |

Each collection has two 256-bit keys:

* the **meta key** (AES-256-GCM) seals each item's details and the collection's index;
* the **secret key** is an X25519 private key; every secret field is sealed to
  its public half. Saving a new password therefore never needs the private
  key, and reading one always does.

Each key is wrapped (AES-256-GCM) by one of two keys:

| | meta key wrapped by | secret key wrapped by |
|---|---|---|
| `login` | password key | password key |
| `passwords` | login's meta key | password key |
| apps' collections | login's meta key | login's meta key |

"Password key" = Argon2id(login password, this collection's own salt and
settings), 32 bytes. `login` and `passwords` have independent salts, so
opening one at login says nothing about the other's key. After the re-ask,
the passwords secret key lives in memory only while some program has grace;
when the last grace ends it is wiped (not just flagged).

## Argon2id

Defaults: t = 3 passes, m = 65536 KiB (64 MiB), p = 4 lanes, 16-byte random
salt (RFC 9106's second recommended setting; about 0.3 s on a mid-range
laptop, 0.1 s on an M4). They are stored with each collection
(`"kdf": {"alg": "argon2id", "t", "m", "p", "salt"}`) and bound into the
wrapped keys' associated data, so lowering them in the file makes the keys
fail to open. When the defaults are raised in a later version, the keys are
wrapped again with the new settings (and a new salt) the next time the
password is at hand (unlock). Files asking for absurd work (t > 16,
m > 2 GiB, p > 16) are refused. Export files use t = 4, m = 256 MiB, p = 4.

## The collection file (version 1)

JSON (UTF-8). Binary values are base64.

```json
{
  "format": "zirah-keyring",
  "version": 1,
  "id": "passwords",
  "label": "Passwords",
  "kdf": {"alg": "argon2id", "t": 3, "m": 65536, "p": 4, "salt": "…"},
  "publicKey": "<X25519 public key, 32 bytes>",
  "keys": {
    "meta":   {"by": "login",    "data": "<seal of the meta key>"},
    "secret": {"by": "password", "data": "<seal of the secret key>"}
  },
  "index": "<seal of the index>",
  "items": [
    {"id": "1f0c…", "meta": "<seal of the item's details>",
     "secrets": {"value": "<sealed to publicKey>", "notes": "…", "otp": "…"}}
  ]
}
```

* `kdf` is present when a key is wrapped by the password; `label` is only for
  showing a locked collection (the trusted copy is in the index).
* A reader refuses other `format` values and any `version` it doesn't know.
* Ids are `[A-Za-z0-9_]` (they become D-Bus object paths and file names).

### Seals

AES-256-GCM seal: `01 ‖ nonce (12, random) ‖ ciphertext ‖ tag (16)`.
Sealed to a public key: `01 ‖ ephemeral X25519 public (32) ‖ nonce (12) ‖
ciphertext ‖ tag (16)`, with the AES key =
HKDF-SHA256(ikm = X25519(ephemeral, recipient), salt = ephemeral public ‖
recipient public, info = `zirah-keyring/1 seal`). Before sealing, every
plaintext becomes `length (4, big-endian) ‖ bytes ‖ zeros` up to a multiple of
32 bytes, so the files don't show how long a password or a title is.

Associated data (`|`-separated UTF-8), which ties every seal to its place:

| Seal | Associated data |
|---|---|
| wrapped key | `zirah-keyring/1\|wrap\|<collection>\|<meta or secret>\|<password or login>\|<kdf canonical or "">\|<public key, base64>` |
| item details | `zirah-keyring/1\|meta\|<collection>\|<item>` |
| secret field | `zirah-keyring/1\|secret\|<collection>\|<item>\|<field>` |
| index | `zirah-keyring/1\|index\|<collection>` |

`kdf canonical` is `argon2id,t=3,m=65536,p=4,salt=<base64>`.

### Index

Sealed with the meta key: `{"label", "created", "modified", "extra", "digest"}`.
`extra` holds collection settings (`passwords`: `"neverSave": [hosts]`).
`digest` is SHA-256 over

```
zirah-keyring/1\n<id>\n<publicKey b64>\nmeta:<by>:<data>\nsecret:<by>:<data>\nkdf:<canonical>\n
item:<id>:<meta>\n  (for each item, sorted by id)
 <field>:<sealed>\n  (for each secret field, sorted by name)
```

so removing, adding, swapping or rolling back single items, or swapping in
another public key (to read future secrets), is detected when the collection
opens; the collection then stays closed. Rolling back the whole file to an
older complete copy can't be detected without state kept elsewhere.

### Item details (inside `meta`)

All collections: `label`, `attributes` (Secret Service attributes, including
libsecret's `xdg:schema`), `contentType`, `created`, `modified`, `creator`
(the program that saved it: its executable's path, `flatpak:<app id>` for a
Store app, `box:<name>:<path>` or `container:<name>:<path>` for a program in
a Lockers box or another Podman container), `creatorZirah` (whether that
program passed the keyring's check for Zirah's own programs when it saved
the item; missing on items saved before 0.9.2), `allowed` (the programs the
person allowed "always", named the same way).

Zirah's own items: one under an `org.zirah.*` schema (not
`org.zirah.Passwords`), saved by a Zirah program, may be used by every
other Zirah program without a prompt (`broker.h`, `callers.h`).

`passwords` items also: `kind` (`login`, `note`, `code`), `title`, `sites`
(hosts), `username`, `hasPassword`, `hasNotes`, `hasCode`, `code`
(`digits`, `period`, `algorithm`, `issuer`; not the seed), `strength` (0–4),
`weak`, `pwCheck`, `lastUsed`, `deleted` (0, or when it went to Recently
deleted; purged after 30 days).

`pwCheck` = HMAC-SHA256(HKDF(passwords meta key, info
`zirah-keyring/1 password-check`), password): it tells "same password" from
"changed" (Firefox's save prompt, reuse in the audit) without the secret key.
It is only readable with the meta key, i.e. while logged in.

Secret fields: `value` (the password, or an app's secret), and for
`passwords` items always also `notes` and `otp` (an `otpauth://totp/…` link),
sealed even when empty so the file doesn't show which items have them.

### Passkeys (kind `passkey`)

A passkey is an item of `passwords` with `kind: "passkey"`, `title` (the
site's name), `sites` ([the RP ID]), `username`, and a `passkey` object:
`rpId`, `rpName`, `credentialId` and `userHandle` (base64url), `userDisplayName`,
`alg` (-7, ES256), `publicKey` (SPKI DER, base64url), `origin`
(the page it was made on), `madeIn` (the app), `discoverable` (true). Its
private key is a fourth secret field, `passkey`: the P-256 key as PKCS#8 DER,
sealed to the collection's public key like any secret (so making a passkey
needs only the meta key, and signing needs the re-ask's key). `value`,
`notes` and `otp` are there and empty. The file shows that an item has four
fields, so that it is a passkey, but not for which site.

The key is read only inside the daemon, to sign; no method returns it,
`GetSecrets` and `Update` refuse passkeys, and the Secret Service view can't
change them. It leaves only in the export file, inside its sealed data, like
everything else. Two passkeys are the same (import) when their RP ID,
credential id and key are. The signature counter is always 0, so none is
kept (a `signCount` from an earlier version is dropped at the next sign-in).

## Export file

```json
{"format": "zirah-keyring-export", "version": 1,
 "kdf": {"alg": "argon2id", "t": 4, "m": 262144, "p": 4, "salt": "…"},
 "data": "<AES-256-GCM seal>"}
```

Key = Argon2id(passphrase, kdf); associated data =
`zirah-keyring-export/1|<kdf canonical>`. Inside: `{"format":
"zirah-keyring-export-data", "version": 1, "exported", "collections": [{"id",
"label", "created", "modified", "aliases", "settings", "items": [{"meta",
"secrets": {field: base64 plaintext}}]}]}`. Recently deleted is left out.
Import merges: an item is skipped when an existing one has the same
credential (`passwords`: kind, sites, username, password, notes, code; other
collections: attributes and value).

The passphrase is typed into the daemon's own prompt, so neither the Passwords
app nor the session bus sees it (a client may also pass one sealed in its bus
session). The file is written and read through a descriptor the app opens, so
the daemon never writes outside its folder.

## Rules

* **login** (and apps' collections): open from login to logout. A program
  reads what it saved; reading another program's item asks "Allow once /
  Always allow / Don't allow" ("always" is stored in the item by executable
  path; "once" covers one read within a minute).
* **passwords**: the list (titles, sites, usernames) needs only `login` open:
  `LoginsFor` works without asking. Secrets, the full list in the app, the
  audit, editing, deleting, export and import need the **re-ask**: the login
  password typed again in the daemon's prompt, which names the program and
  the site. It gives *that program* five minutes ("grace"), so Passwords being
  unlocked doesn't let another program read quietly. Locking the screen,
  suspending, `Lock()`, or the last grace ending wipes the key.
* **Saving** a new login never asks (it's sealed to the public key);
  replacing the password of an existing login asks (it overwrites a secret).
* **Passkeys:** saving one always asks for the login password in the Save
  sheet (and gives the program its five minutes); signing in needs the
  passwords' key, so it follows the re-ask and the grace like filling.

## Login hand-off

1. `auth`: the module keeps a copy of the typed password (`pam_set_data`,
   wiped by its cleanup when PAM ends).
2. `session` open: fork; the child forks again and exits (the login doesn't
   wait). The grandchild, still root, connects to
   `$XDG_RUNTIME_DIR/zirah-keyring/control`, retrying for 30 s while the
   user's service manager starts. systemd owns that socket
   (`zirah-keyring.socket`, 0600 in a 0700 folder) from the moment the user
   manager runs, and connecting starts the daemon. Each step there is opened
   `O_PATH|O_NOFOLLOW` and must be the user's (the folders writable by nobody
   else), `connect()` goes through `/proc/self/fd` to that very inode, and the
   listener must run as the user.
3. Then it sets groups, gid and uid to the user's (all three ids), makes
   itself non-dumpable, writes the password into a pipe and execs
   `zirah-keyring --pam-helper unlock --socket-fd=3` with the pipe as stdin,
   the connection as fd 3 and a fixed environment (`HOME`, `USER`, `LOGNAME`,
   `XDG_RUNTIME_DIR`, `PATH`, `LANG`). The helper sends the password over it.
   (No socket in time: the helper connects itself, as the user.)
4. The daemon accepts peers with its own uid and root. The kernel keeps the
   credentials of `connect()` for the connection's life (`SO_PEERCRED`), so
   it sees uid 0 on PAM's connection and on none a program of the user
   opens. On root's, it opens `login` with the password, or creates the
   keyring on the first login, and forgets the password; if the password
   doesn't open it (changed elsewhere), it keeps it in locked memory until
   the person types the old one once, then wraps the keys with the new one.
   On a connection of the user's, it only opens an existing keyring with its
   password (`zirah-keyring --unlock`); five wrong ones and those aren't
   heard until the next login.

Password changes (`chauthtok`, PAM's update phase, run by setuid `passwd` as
root): the same hand-off with `old NUL new` (2 s for the socket); a running
daemon wraps its keys again, otherwise the helper does it on the files
itself. Only root's connection may change the keyring's password. Root
changing someone's password gives no old password: that keyring asks for the
old one at its next use. After a finger login, `pam_zirah_finger` hands the
keyring's keys over the same way (`unlock-keys`, op `K`), root's connection
only.

Why it's safe: the password is never on disk; root only finds and connects
to the socket, checked as above, and does nothing else with the user's files
(nothing is written before the drop); the helper, the daemon and the prompts
aren't dumpable, so the user's other programs can't ptrace them or read
`/proc/PID/mem`; the socket is the user's alone. Every failure is ignored by
PAM: the keyring then simply stays locked and asks when needed.

## Bus sessions (org.zirah.Keyring)

See `client/sessioncrypto.h`: X25519 between the program and the daemon,
HKDF-SHA256, AES-256-GCM over small JSON objects with the direction, method
and session path as associated data. The Secret Service side uses the spec's
`dh-ietf1024-sha256-aes128-cbc-pkcs7` (what libsecret uses by default) or
`plain` (allowed by the spec; secrets then cross the bus in the clear, which
is the client's choice).

## Limits (honestly)

* Every program of the same user is the same to the kernel. Programs are told
  apart by `/proc/PID/exe`, which can't be faked, but a program can start an
  allowed executable with `LD_PRELOAD` or its own arguments, or use an
  interpreter an allowed script also uses (`python3`). The per-program rules
  stop accidental and quiet reads and make attempts visible as prompts; they
  are not a wall against a hostile program already running as the user, which
  could also replace the control socket before the daemon starts. A program
  that makes itself non-dumpable can't be identified and shows as "An unknown
  program" (its grace is per bus connection, "Always allow" isn't offered).
  The shell and the lock screen are non-dumpable (setgid to their own
  groups) and are recognised by that group instead (`src/capture/trust.hpp`).
* A program's own items and "Always allow" go by the executable's path, and
  a path names a program only when the caller runs the very file at that path
  here (same device and inode, `CallerResolver::runsProgramAt`, with
  `/usr`'s files followed across add-on merges: the keyring pins each merge's
  layers as the mount table changes, and a program started before the
  current merge, which the kernel shows from its own merge's root
  (`/libexec/zirah-phone-engine`), is named by the `/usr` file it runs,
  `CallerResolver::programAt`): a file bind-mounted over
  `/usr/bin/zirah-shell` in a namespace of its own, or a container's own
  `/usr/bin/python3`, isn't that program. A program in a Podman container (a
  conmon among its parents) is named by its container, `box:<name>:<path>`
  ("python3 in the Linux box “dev”"), as strong as a path here: anything of
  the person's can `podman exec` into the box. Anything else that doesn't run
  the file it shows is "an unknown program", and the prompt says what it
  claimed. Another mount namespace alone isn't held against a program that
  runs the very file (Zirah's sealed apps run in their own): the other
  libraries it could load there are what `LD_PRELOAD` does here, above. A
  program whose file was replaced while it runs (` (deleted)`) keeps its path
  only in a folder of the person's, seen from the keyring's own mount
  namespace; one under `/usr` is asked about until it starts again.
* Prompts are buttons and a text field: a program that can inject input
  through the compositor (virtual keyboard/pointer protocols) could press
  "Allow"; it still can't type a password it doesn't know.
* Qt's strings and D-Bus buffers may hold copies of secrets we can't wipe;
  keys and passwords being checked live in a locked, non-dumped pool.
* Rolling back a whole collection file to an older copy isn't detected.
* Zirah Store (Flatpak) apps are told apart by their app id, from the
  `/.flatpak-info` in their sandbox (Flatpak binds the app's into its D-Bus
  proxy's sandbox too); the identity is `flatpak:<id>`, never a path, and a
  systemd scope `app-flatpak-<id>-N.scope`, when there, must name the same
  app. A sandbox that names no app is "an unknown program". Items Store apps
  saved before were kept under their D-Bus proxy's path
  (`/usr/bin/xdg-dbus-proxy`); that path now names nobody, so every read of
  them is asked about. A program outside any sandbox could fake the file in a
  user namespace of its own, or simply `flatpak run` the app's own command:
  as above, the rules don't wall the user's own programs off.
* The service's sandbox is the syscall filter (no sockets but `AF_UNIX`, so
  no network; no W+X memory; no namespaces, set-uid or privilege gain), not
  mount namespaces: in a user service those bring a user namespace, from
  which `/proc/PID/exe` of the calling programs can't be read, and the
  keyring could no longer tell who asks. See `data/zirah-keyring.service.in`.
