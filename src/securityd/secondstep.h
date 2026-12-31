// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Remote's second step at sign-in (src/remote/CONTRACT.md "A second
// step"): after the account's password, six numbers from any authenticator
// app on the person's phone (RFC 6238 TOTP: HMAC-SHA-1, 6 digits, 30 s, what
// every such app reads from a QR code). The secret is made and kept by this
// service only (root's, 0600, beside the door's keys): never in the person's
// home, never sent to the shell, which only passes the numbers on.
#include <QByteArray>
#include <QString>

namespace secondstep
{
constexpr int kPeriod = 30;
constexpr int kDigits = 6;
constexpr int kKeyBytes = 20;   // 160 bits, RFC 4226's choice

// A new secret: 20 random bytes (OpenSSL's RAND_bytes); empty if there's no randomness
QByteArray makeKey();
// What the QR code holds: otpauth://totp/Zirah:<account>@<computer>?secret=…&issuer=Zirah
QString link(const QByteArray &key, const QString &account, const QString &computer);
// The secret as people type it into an app that can't scan: base32, in fours
QString typed(const QByteArray &key);
// The time step the six numbers belong to: this one, or the one before or
// after (a phone's clock is off by a few seconds), never one at or before
// last (each code works once). -1 when they're none of these, or not six digits
qint64 check(const QByteArray &key, const QString &code, qint64 unixTime, qint64 last);
// The six numbers at a time (for the tests and the stand-in app)
QString codeAt(const QByteArray &key, qint64 unixTime);
}
