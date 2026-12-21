// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What other services keep about the packed folders, and above all their older versions
// (org.zirah.Versions, src/versions): packed with them, forgotten here, put back at home.
//
// Two rules. Nothing is forgotten that wasn't packed first: a service that can't answer now
// isn't one with nothing to give. And what couldn't be forgotten is said, never passed over.
#include "trip.h"

#include <QDBusConnection>
#include <QDBusMessage>

#include <functional>

namespace travel
{
/**
 * This Zirah doesn't have that part (its `program` isn't installed): there's nothing of it to pack or to forget.
 * Nobody answering isn't enough: a service that's stopped, or just starting again, has its files all the same.
 */
bool notHere(const QDBusMessage &reply, const QString &program);
/** Asks, up to three times (`pause` ms apart): true when it's done, or the error is one that's `fine`. */
bool insist(const char *what, const std::function<QDBusMessage()> &ask, int pause, const std::function<bool(const QDBusMessage &)> &fine);

class OlderVersions
{
  public:
    explicit OlderVersions(const QDBusConnection &bus, int pause = 3000, const QString &program = QStringLiteral("/usr/libexec/zirah/zirah-versiond"))
        : m_bus(bus), m_pause(pause), m_program(program) {}
    /** Every version of every file in these folders, into the parcel. Not all of them: not good, and packing stops. */
    Outcome pack(const QStringList &folders, const QByteArray &parcel);
    bool forget(const QStringList &folders);
    /** "versions": how many are back; "versionsMissing": how many aren't, though they could have been. */
    void back(const QByteArray &parcel, QJsonObject *report);

  private:
    QDBusMessage ask(const QString &method, const QVariantList &with);
    bool absent(const QDBusMessage &reply) const { return notHere(reply, m_program); }
    QDBusConnection m_bus;
    int m_pause;
    QString m_program;
};
}
