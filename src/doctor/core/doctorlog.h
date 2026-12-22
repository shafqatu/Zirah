// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
/*  The Doctor's log (board DoctorClean, "Doctor's log"): one place for
    everything Doctor changed, with Undo for 30 days.

      ~/.local/share/zirah/doctor/log.json     the entries, newest first
      ~/.local/share/zirah/doctor/held/ID/N    what an entry holds back

    Three ways a thing goes, and each says how it comes back:
      gone   it can be fetched again (an unused container image): removed now (pick P3)
      held   it's not yours to lose and can't be fetched (settings left by a removed
             app): moved into held/, and back with Undo; let go after 30 days
      trash  it's yours (a copy of a photo): into the Trash, as Files does; Undo puts
             it back while it's still there
    Changes that aren't things (an app no longer starting at sign-in, a start
    that no longer waits for a drive) are entries too, with an undo the app
    side does (undo.kind "startup", "nofail").

    entry { id, when, title, text, from, until, undone, items: [item…], undo: {kind, …} }
    item  { name, bytes, state: gone|held|trash|back|let-go, path, kept }
*/
#include <QDateTime>
#include <QJsonArray>
#include <QJsonObject>
#include <QString>

namespace doctor
{
class Log
{
public:
    static constexpr qint64 kKeepSeconds = 30LL * 24 * 3600;

    /** The log in `dir` (~/.local/share/zirah/doctor by default; tests give their own). */
    explicit Log(const QString &dir = QString());
    QString dir() const { return m_dir; }

    /** The entries, newest first. */
    QJsonArray entries() const;
    QJsonObject entry(const QString &id) const;
    /** Writes a new entry (its id, when and until filled in, `now` by default). Returns its id. */
    QString add(QJsonObject entry, const QDateTime &now = QDateTime::currentDateTime());
    /** Changes an entry (its undo done, its items let go). */
    bool update(const QJsonObject &entry);

    /** Moves `path` into the entry's held folder; fills `item` (name, bytes, state, path, kept).
     *  Only within one file system (a rename): anything else is refused, never copied. */
    bool hold(const QString &entryId, const QString &path, QJsonObject &item, QString *why = nullptr);
    /** Moves `path` to the person's Trash; fills `item`. */
    bool trash(const QString &path, QJsonObject &item, QString *why = nullptr);

    /** Puts back what entry `id` holds or sent to the Trash. Items that can't come
     *  back (gone, let go, or something is in their place now) stay as they are;
     *  `why` says so. Returns how many came back. */
    int undoItems(const QString &id, QString *why = nullptr);
    /** Marks the entry undone (after the app side undid a change). */
    void markUndone(const QString &id, const QDateTime &now = QDateTime::currentDateTime());

    /** What the log holds back, in bytes. */
    qint64 heldBytes() const;
    /** Lets go of what was held more than 30 days (or everything, `all`), for good,
     *  and says so in an entry of its own. Returns the bytes let go. */
    qint64 letGo(const QDateTime &now = QDateTime::currentDateTime(), bool all = false);

    /** The size of a file or a folder, links not followed. */
    static qint64 sizeOf(const QString &path);

private:
    QJsonArray read() const;
    bool write(const QJsonArray &all) const;
    QString m_dir;
};
}
