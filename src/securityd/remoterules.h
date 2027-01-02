// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Remote's rules for work (src/remote/CONTRACT.md "Rules"; the canvas
// board W9 "What administrators need"): what may go across in a session, how
// long sessions last, who may pair a computer, and where the log goes. One set
// for the Zirah, kept by the security service (remote.h) with its other remote
// settings; Control Panel › Remote access › Remote desktop › Rules shows them.
//
// A company sets the same rules for many Zirahs at once with a file signed by
// its own Ed25519 key, copied to each:
//
//   /etc/zirah/remote/company.pub   the company's public key (64 hex digits,
//                                   or a PEM "PUBLIC KEY"), put there by an
//                                   administrator or by Control Panel's "Use
//                                   a company key…" (the administrator's password)
//   /etc/zirah/remote/rules.json    {"company": "Name", "serial": N,
//                                    "rules": {any of the rules}, "forget": [app key ids]}
//   /etc/zirah/remote/rules.json.sig  Ed25519 over rules.json's bytes, 64 bytes
//                                   as `openssl pkeyutl -sign -rawin` writes it
//
// What the file sets, nobody changes on the page (it says "Set by your
// company"). Only a higher serial than the last one taken with that key is
// taken, so an older file can't come back. A broken file, or one the key
// didn't sign, is refused, logged and shown; the last one taken stays.
// `forget` ends and forgets those apps on this Zirah at once, and while they're
// listed they can't pair again. zirah-remote-rules (rulestool.cpp) makes a key,
// signs a file and checks one, with the same checks as here.
//
// This file is plain logic (no files read but the three, nothing saved), for
// the service, the tool and tests/tst_remoterules.cpp.
#include <QByteArray>
#include <QHostAddress>
#include <QJsonObject>
#include <QString>
#include <QStringList>

namespace remoterules {

// The rules and their values. Defaults: everything as Zirah 0.9.13 did it.
// Each way a thing can leave the Zirah is a rule of its own (the board A13,
// picked 1 Jan 2027: the administrator decides what may go to people's own
// computers; the app's own choice counts only where the rule lets it)
struct Rules {
    bool printing = true;     // the printer "On <computer>": pages to the app's computer
    bool filesFrom = true;    // Files › Send to: files from the Zirah to the app's computer
    bool filesTo = true;      // files dropped on the app's window, to the Zirah's Downloads
    bool copyFrom = true;     // copying from the Zirah to the app's computer, text and pictures
    bool copyTo = true;       // copying from the app's computer to the Zirah, text and pictures
    bool sound = true;        // the Zirah's sound on the app's computer
    bool microphone = true;   // the app's microphone here (still off until asked, each time)
    int comeBack = 600;       // seconds a dropped session is kept (120..28800)
    int endAfter = 0;         // seconds after signing in a session ends (0: never; 3600..86400)
    bool adminPairs = true;   // only administrators may pair a computer
    QString logTo;            // "" off, or host[:port]: syslog over TLS (RFC 5425), 6514 unless said
    bool operator==(const Rules &o) const;
};

// Every rule's name, as the files, the status and Control Panel say them
extern const QStringList kNames;
// The on/off parts of a session, as the line names them (desk.rs RULED)
extern const QStringList kParts;

constexpr int kLogPort = 6514;   // RFC 5425's
constexpr qint64 kMostFile = 256 * 1024;
constexpr int kMostForget = 10000;

// One rule's value checked and set: "" or why not (for the log and the tool)
QString setOne(Rules &r, const QString &name, const QJsonValue &v);
// 0.9.14's first names, before each way was a rule of its own, read as both
// ways (the review's L8: never failing open): "clipboard" as copyFrom and
// copyTo, "files" as filesFrom and filesTo; with a way's own name there too,
// off wins. One that isn't true or false is read as off, and said in *why
QJsonObject withOldNames(const QJsonObject &o, QString *why = nullptr);
// A rules object (the old names as withOldNames reads them): each name it
// knows must have a right value (else the whole of it is refused: why); names
// it doesn't know go in *unknown. *set: the names it set, in kNames' order
QString fromJson(const QJsonObject &o, Rules *out, QStringList *set, QStringList *unknown);
QJsonObject toJson(const Rules &r);
QJsonValue valueOf(const Rules &r, const QString &name);
// Whether `to` asks only less than `from`, for one rule (anyone at the computer
// may; more takes the administrator's password): a part off, a shorter
// come-back, sessions ending sooner, only administrators pairing. Where the
// log goes is the administrator's either way (it's their record), so it's never less
bool less(const Rules &from, const Rules &to, const QString &name);
// The parts off, as the line names them (desk.rs RULED): "print", "send"
// (files from the Zirah), "files" (files to it), "copy-from" and "copy-to"
// (copying one way), "clipboard" for both ways, "sound", "mic"
QStringList offForLine(const Rules &r);
// The rules a Zirah of desks starts with (W8, when Desks is turned on):
// nothing leaves for people's own computers, no pages and no files; files
// to the Zirah and copying both ways stay on. W8's card says it: "People on
// desks can't print or take files to their own computers. An administrator
// can change this at Rules."
Rules desksDefaults();

// A host as typed, for the log or a relay: a DNS name of two parts or more
// (not .local, not localhost), an IPv4 address, or an IPv6 one (in [] or not).
// "" (and *host made plain: small letters, no brackets, no dot at its end) or
// why not: "empty", "bad", "self" (this computer, or no other computer's)
QString hostWhy(const QString &in, QString *host);
// "host[:port]", as "Send the log to" takes it: "" and *host, *port, or why
// not: "empty", "bad", "self", "port"
QString logToWhy(const QString &in, QString *host = nullptr, int *port = nullptr);
// The same, written one way: "logs.example.com", "203.0.113.5:1514", "[2001:db8::1]"
QString logToText(const QString &host, int port);

// Addresses (also the relay's, remote.cpp): nowhere another computer can be
// (this computer itself, nowhere, a group, the wire only, RFC 6666's discard
// prefix); an IPv6 address that carries an IPv4 one, as that; an address as
// typed, strictly (four numbers, or IPv6 without a scope), else null
bool odd(const QHostAddress &a);
QHostAddress plainAddress(const QHostAddress &in);
QHostAddress literal(const QString &host);
// An Ed25519 public key nobody should trust: a point of small order (anyone
// can sign as it), or y written as p or more; its sign bit aside (libsodium's list)
bool weakKey(const QByteArray &raw);

// The company's key from company.pub's text: 64 hex digits, or PEM "PUBLIC
// KEY" (SubjectPublicKeyInfo of Ed25519). The raw 32 bytes, or empty
QByteArray publicKeyOf(const QByteArray &text);
// Its print, as the page and the log show it: the first 8 bytes of its SHA-256, in hex
QString keyPrint(const QByteArray &raw);
// Ed25519 (RFC 8032, OpenSSL) over data with the raw key
bool verify(const QByteArray &raw, const QByteArray &data, const QByteArray &sig);
// An app's key id, as the line gives it (keys.rs key_id: the first 8 bytes of
// its Ed25519 key's SHA-256, 16 hex): from 16 hex, or from its 64-hex key; else ""
QString appId(const QString &said);

// rules.json's contents
struct File {
    QString company;
    qint64 serial = 0;
    Rules rules;             // the defaults, with what it sets
    QStringList set;         // the rules it sets, in kNames' order
    QStringList unknown;     // names it has that this Zirah doesn't know (ignored)
    QStringList forget;      // app key ids (16 hex), each once
};
// Checked: "" or why not (for the log, the page and the tool)
QString parse(const QByteArray &json, File *out);

// What became of the company's files in /etc/zirah/remote (or dir)
struct Read {
    // none: no rules.json (or neither file); ok: taken; same: the one taken
    // already; and refused: no-key (no company.pub), bad-key (not a key, or a
    // weak one), no-signature, bad-signature, broken (why), older (its serial
    // is below the last one taken), reused (the same serial as one taken,
    // other contents)
    QString state;
    QString why;
    File file;
    QByteArray key;          // the raw key read, if any
    QByteArray sha256;       // of rules.json's bytes
    QByteArray json, sig;    // as read (what's kept, once taken)
};
// lastSerial and lastSha: what was taken with this key before (0 and empty: nothing)
// rootOnly: the folder and the files must be root's and nobody else's to
// write (as on a Zirah; tests and the tool's check of a copy say false)
Read readDir(const QString &dir, qint64 lastSerial, const QByteArray &lastSha, bool rootOnly = true);
// The same, for bytes already read (the tool, tests, and what the service kept)
Read check(const QByteArray &keyText, const QByteArray &json, const QByteArray &sig, qint64 lastSerial, const QByteArray &lastSha);

extern const QString kDir;   // /etc/zirah/remote

}   // namespace remoterules
