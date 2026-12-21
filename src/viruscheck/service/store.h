// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// What's locked away (../CONTRACT.md): files on the list of known viruses that
// someone chose to keep for 30 days. Each is scrambled with a key of its own
// (AES-256), so nothing on this computer can open or run it by mistake, and
// its key goes with it when it's deleted. Root's folder, one part per person:
//
//   <root>/<uid>/<id>.locked    the file, scrambled
//   <root>/<uid>/<id>.json      its name, place, virus, when, size, SHA-256 and key
//   <root>/<uid>/let-through    SHA-256s this person put back
#include <QByteArray>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

#include <sys/types.h>

namespace viruses
{
inline constexpr int kDays = 30;
inline constexpr qint64 kMostFile = 2LL << 30, kMostPerson = 8LL << 30;

class Store
{
public:
    explicit Store(const QString &root = QStringLiteral("/var/lib/zirah-viruses")) : m_root(root) {}

    /** Copies what's open as fd, scrambled. Returns its id, or "" with a reason. about: {name, place, virus, marks}. */
    QString lockAway(uid_t who, int fd, const QJsonObject &about, QString *why) const;
    /** [{id, name, place, virus, when, days, bytes, mode, marks}], newest first. */
    QJsonArray list(uid_t who) const;
    int count(uid_t who) const;
    /** The file again, open to read, checked (SHA-256); lets it through from now on. -1 with a reason. */
    int putBack(uid_t who, const QString &id, QString *why) const;
    bool remove(uid_t who, const QString &id) const;
    bool letThrough(uid_t who, const QString &sha256) const;
    /** Deletes what's older than 30 days. Returns how many are left, of everyone's. */
    int tidy(qint64 now) const;

private:
    QString folder(uid_t who) const { return m_root + u'/' + QString::number(who); }
    QJsonObject read(uid_t who, const QString &id) const;
    QString m_root;
};
}   // namespace viruses
