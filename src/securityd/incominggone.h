#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// An app that wants to accept connections is asked about once it listens
// (service.cpp, scanListeners: the card "… wants to accept connections").
// If it stops listening before anyone answers (it quit, or closed that
// port), the question goes at the next look (every 2 s), and the card with
// it: there's no door left to open. Until 0.9.13 it stayed up for its two
// minutes, asking about nothing. Nothing is decided by its going: the
// program isn't asked again while it runs, as after the two minutes, and an
// answer given while it still listened counts as before. A question whose
// answer is on its way (polkit checking the person) stays until it lands.
#include <QHash>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QtGlobal>

namespace zirah::incoming
{
// A door: whose app (its identity's key and the person's uid), and which port
struct Door {
    QString key;
    uint uid = 0;
    QString proto;   // tcp | udp
    quint16 port = 0;
    bool operator==(const Door &o) const { return key == o.key && uid == o.uid && proto == o.proto && port == o.port; }
};

// The open questions (id → door) that nothing listens behind any more. The
// same app, the same person, the same port: another copy of the program
// (a new process) listening there still counts.
inline QStringList gone(const QHash<QString, Door> &asked, const QSet<QString> &answering, const QList<Door> &listening)
{
    QStringList out;
    for (auto it = asked.cbegin(); it != asked.cend(); ++it)
        if (!answering.contains(it.key()) && !listening.contains(it.value())) out.append(it.key());
    out.sort();
    return out;
}
} // namespace zirah::incoming
