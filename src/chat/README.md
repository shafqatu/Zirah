# Zirah Chat

Messages sealed end to end, through community chatmail relays, on
[Delta Chat](https://delta.chat)'s core (chatmail/core, MPL-2.0). People reach
you with your invitation, a QR code or a link; you need no phone number and no
e-mail address. Chat talks with Delta Chat on phones and other computers.

Designed on the canvas boards ChatStart, ChatMain and ChatAdd (28 Dec 2026, all
seven picks as recommended: layout A, two panes; calls in 0.9.12).

## Parts

| Program | What it does |
| --- | --- |
| `/usr/bin/zirah-chat` | The window, Qt Quick. Sealed (`zirah-seal chat`): no network, no D-Bus, AppArmor `zirah-chat`. |
| `/usr/libexec/zirah-chatd` | The service: runs the core, passes the window's requests to it, says when messages come (notifications, the dock's count), keeps an hourly copy of the database for Backup. User unit `zirah-chat.service`, started by `zirah-chat.socket` or at login once Chat is set up. |
| `/usr/libexec/zirah/deltachat-rpc-server` | Delta Chat's core, built from source by `scripts/build-deltachat.sh` (`make pkg-deltachat`) with Debian's OpenSSL and SQLCipher. Sealed (`zirah-seal chat-core`): network, its own folder only, AppArmor `zirah-chat-core`. |

They speak JSON-RPC 2.0, one object per line (`core/rpcline.*`): the window to
the service over `$XDG_RUNTIME_DIR/zirah-chat/chat.sock` (the person's own
uid only), the service to the core over its stdin and stdout. The service's own
methods start with `zirah.` (hello, settings, setSettings, copyNow,
restartEngine); the core's events reach every window as `event` notices, and a
window can't ask for them itself.

The core's JSON names are camelCase, except a few it keeps with underscores:
a message list item's `msg_id`, a QR code's `contact_id` and `is_v3`, and the
`chat_id`/`msg_id` of `ChatDeleted` and the call events. `chat::field()` and
the window try both; check a new name against deltachat-jsonrpc's serde
attributes, not by guessing.

The core writes some texts itself: the names of its own chats ("Saved
messages", "Messages from Chat"), notes in chats ("%2$s added %1$s."), what a
message is in the chat list, its own messages to the person. The service gives
it them in the person's language and Zirah's words when it starts
(`set_stock_strings`, `daemon/corewords.cpp`, numbered as in the core's
`stock_str.rs`); a new core may add numbers, so read its `stock_str.rs` diff.

## Where things are

* `~/.local/share/zirah/chat/accounts/` the core's profiles (keys, database,
  received files). Only the core reads the databases; the window reads the
  files it shows.
* `~/.local/share/zirah/chat/outbox/` files a window staged to send, and backup
  files on their way into Documents; cleared after a day.
* `~/.local/share/zirah/chat/backup-copy/` the hourly whole copy of each
  database (`VACUUM INTO`). Backup leaves the live database out and keeps this;
  after a restore the service puts it back when the live one is missing.
* `~/.config/zirah/chat.json` notifications on, previews on.

## What isn't there yet

* Calls (0.9.12): a call that comes says so in a notification.
* Voice messages and video play by opening the file (copied to Downloads);
  the sealed window has no sound or camera.
* Messages the core wrote before (the first welcome, older notes) stay in the
  language they were written in; only new ones follow the person's language.
* The core's request for donations to Delta Chat's makers stays in its own
  English (`corewords.cpp` leaves it out).

## Tests

`zirah-chat-unit src/chat/tests/fakecore.py`: the JSON-RPC line, the service
between two windows and a stand-in core, and the core's texts as it takes them.

`tests/other_side.py`: the other side for a test machine, a plain core on
another machine (the build VM) with a throwaway relay address; it answers what
it gets (pong, a picture, an edit, a file's size).
