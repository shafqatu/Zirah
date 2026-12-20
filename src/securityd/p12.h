// SPDX-License-Identifier: GPL-3.0-or-later
// A person's certificate for a VPN: a .p12 (or .pfx) file and its password.
// OpenSSL opens it, also the old files Windows and routers still write (RC2, 3DES).

#pragma once

#include "tools.h"

#include <QTemporaryDir>

namespace p12 {

struct Opened {
    bool ok = false;
    bool wrongPassword = false;
    QByteArray cert;      // the person's certificate, PEM
    QByteArray others;    // the ones that vouch for it, when the file has them, PEM
    QByteArray key;       // its private key, PEM, only when asked for
};

inline Opened open(const QByteArray &data, const QByteArray &password, bool withKey = false)
{
    Opened o;
    QTemporaryDir dir(QStringLiteral("/run/ferrix-p12-XXXXXX"));   // only its owner can look in; memory, not a disk
    if (data.isEmpty() || !dir.isValid()) return o;
    const QString file = dir.filePath(QStringLiteral("f"));
    if (!tools::writeFile(file, data, 0600)) return o;
    const auto ask = [&](const QStringList &more) {
        return tools::run(QStringLiteral("/usr/bin/openssl"), QStringList{QStringLiteral("pkcs12"), QStringLiteral("-in"), file, QStringLiteral("-passin"), QStringLiteral("stdin")} + more,
                          password + '\n', 8000);
    };
    for (const QStringList &old : {QStringList{}, QStringList{QStringLiteral("-legacy")}}) {
        const tools::Ran r = ask(old + QStringList{QStringLiteral("-nokeys"), QStringLiteral("-clcerts")});
        if (r.ok && r.out.contains("BEGIN CERTIFICATE")) {
            o.ok = true;
            o.wrongPassword = false;
            o.cert = r.out.mid(r.out.indexOf("-----BEGIN CERTIFICATE"));
            o.others = ask(old + QStringList{QStringLiteral("-nokeys"), QStringLiteral("-cacerts")}).out;
            if (withKey) o.key = ask(old + QStringList{QStringLiteral("-nocerts"), QStringLiteral("-noenc")}).out;
            return o;
        }
        if (r.err.contains("invalid password") || r.err.contains("mac verify")) o.wrongPassword = true;
    }
    return o;
}

}   // namespace p12
