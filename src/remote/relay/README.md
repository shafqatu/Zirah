# zirah-relay: a relay your company runs itself

Zirah Remote reaches a Zirah directly: on its own network, or from outside
when the router in front of it passes UDP port 4741 (or TCP port 443) to it.
Where that can't be done (an office behind the company's firewall, a home
whose router can't pass a port), a relay can carry the line instead: a
computer both the Zirahs and the people reaching them can reach, running
`zirah-relay`.

The relay carries sealed packets and sees nothing inside them. The seal, the
keys kept at pairing, the password and the second step are between the app
and the Zirah, end to end. A relay that someone takes over can drop or slow
the packets, and learn which address talks to which Zirah, when and how much;
never the picture, what is typed, a password or a private key. It does see
each Zirah's public key when it links (that's how it checks its list). Each
paired app knocks with a secret of its own that the relay never has, so
someone who has taken the relay over can't knock on a Zirah's own port; only
while a Zirah still has an app paired from before Zirah 0.9.14 (Zirah Remote
0.1.0 or 0.1.1, not updated yet) could they, with its public key, and even then they
can't get in, as only an app paired with it can. Keep the relay as you keep
your other servers.
Pairing never goes through a relay: an app is paired on the Zirah's own
network, or at its own address, first.

## What it needs

- A computer that is on all the time, with an address the Zirahs and the
  apps can both reach: a public address, or one inside the company network
  for people on its VPN. Give it a name in DNS (relay.example.com).
- UDP port 443 and TCP port 443 open to it (TCP is for networks that let no
  UDP through). The UDP port can be another one, given with the address on
  each Zirah; TCP is always 443 as the world sees it (passed on to another
  port inside, if you like). The relay answers nobody who doesn't know its key, so to
  anyone else both ports look closed.
- Zirah has it already (`/usr/bin/zirah-relay`, off until you turn it on).
  Anywhere else: the container below.

## Setting it up

On the relay, as root:

1. Its key, made the first time:

       zirah-relay key

   It prints 64 hex digits. They aren't secret, but they are what each
   Zirah checks the relay by, so copy them in full.

2. On each Zirah: Control Panel › Remote access › Reach it through. Type the
   relay's name (relay.example.com, or relay.example.com:PORT when it isn't
   443) and its key. The page shows that Zirah's own key: copy it.

3. On the relay, take that Zirah (the name is only for you and the log):

       zirah-relay allow ZIRAH-KEY "Reception PC"

4. Turn the relay on, now and at each start:

       systemctl enable --now zirah-relay

Control Panel on the Zirah says when it is linked, and whether over UDP or
TCP. An app already paired learns the relay from the Zirah the next time
it connects to it directly (never while pairing), and from then on tries it
whenever the Zirah's own address doesn't answer. "This connection" in the app says "Through the
relay (relay.example.com)".

## Each day

    zirah-relay list                   the Zirahs it takes: id, name
    zirah-relay allow KEY [NAME]       one more (or a new name)
    zirah-relay forget KEY             no longer: its key, or its id from list
    journalctl -u zirah-relay          links coming and going, flows carried

The relay reads its list again within 2 seconds of a change; a Zirah
forgotten is let go at once, and its apps with it. No restart is needed.
The list (`/etc/zirah-relay/allowed.json`) holds the SHA-256 of each
Zirah's key, never the key itself, so the file gives nobody a Zirah's key.

It logs when each Zirah links and unlinks, how long it was linked and how
many flows (apps' connections) it carried, and every 10 minutes how many
each has now. It never logs what is in them, nor the apps' addresses.

## What a Zirah's page says

- **Linked**: over UDP, or over TCP where its network lets no UDP out.
- **Refused, not allowed**: its key isn't on the relay's list (`allow` it),
  or it was forgotten there.
- **Refused, key changed**: something answered at the relay's address with
  another key than the one given. Someone may be in between; or the relay
  was set up again with a new key (then type its new key on each Zirah).
- **Refused, full**: the relay has as many Zirahs linked as it takes
  (`links`, below).
- **Unreachable**: nothing answered, over UDP or TCP. The relay may be off,
  its ports closed on the way, or the key typed on the Zirah not its key:
  the relay answers nobody without it, so a wrong key looks like no relay.

## Settings

`/etc/zirah-relay/relay.json`, a JSON object; every setting may be left
out (it uses the one shown then). Restart it after a change
(`systemctl restart zirah-relay`).

| setting | when left out | what it is |
|---|---|---|
| `listen` | `"::"` | where it listens: every address, IPv6 and IPv4 |
| `port` | `443` | its UDP port |
| `tcpPort` | `443` | its TCP port (`0`: none). Zirahs and apps try TCP on 443 only, so the port the outside world sees must be 443; a router or container that passes 443 to another port here (as below) is fine |
| `links` | `1000` | Zirahs linked at once |
| `flowsPerZirah` | `64` | apps' connections to one Zirah at once |
| `fromOnePlace` | `8` | connections from one place (an IPv4 address, an IPv6 /64) at once |
| `newAMinute` | `10` | new connections from one place a minute |
| `flowMbits` | `60` | each connection's speed at most, each way, in Mbit/s |
| `idleSeconds` | `30` | a connection with nothing either way for this long is let go |

Over UDP an app's connection counts toward these once its address is
proved (it answers the Zirah's first packets, which only that address
gets); until then it's one of a Zirah's 16 unproven ones at most, is let
go after 10 s, and gets back no more than 3 times what came from it.
| `keyFile` | `"/var/lib/zirah-relay/key.json"` | its key |
| `allowFile` | `"/etc/zirah-relay/allowed.json"` | the Zirahs it takes (`allow` writes it) |

For example, a relay on another port, for fewer people:

    {"port": 4443, "links": 50}

A setting it doesn't know, or a number out of range, stops it with a word
in the log rather than being taken as something else.

## Its key

`/var/lib/zirah-relay/key.json`, readable by the relay alone. Keep it when
you move the relay to another computer (copy it there, mode 0600), and the
Zirahs keep linking. A new key means typing it on each Zirah again.

## In a container

`Containerfile` here builds it from Debian 13's own packages. Inside it
listens on 8443, without root; the host's 443 goes there:

    podman build -f src/remote/relay/Containerfile -t zirah-relay .
    podman run --rm -v zirah-relay-key:/var/lib/zirah-relay zirah-relay key
    podman run --rm --user root -v /etc/zirah-relay:/etc/zirah-relay zirah-relay allow KEY "Reception PC"
    podman run -d --name zirah-relay --restart=always \
        -p 443:8443/udp -p 443:8443/tcp \
        -v zirah-relay-key:/var/lib/zirah-relay -v /etc/zirah-relay:/etc/zirah-relay:ro \
        zirah-relay

## How it works

src/remote/CONTRACT.md, "Through a relay", says it all: the link each Zirah
keeps to the relay (QUIC with the same seal as the line, the relay's key
pinned, the Zirah's on the list), the packets it carries and how each is
checked, and the limits.
