#pragma once
// Zirah Remote for work: printing to the app's computer, and Files › Send to
// <computer>, the shell's side (src/remote/CONTRACT.md "Printing and files
// back"). For each person let in to see and use whose app takes them
// ("print", "send"):
//
//   - The printer "On <their computer>": zirah-remote-printer (root, its
//     socket; src/remotedesktop/print/printer.cpp) makes it in CUPS for this
//     person alone while they're connected, and hands each job's connection
//     from cupsd's zirah-remote backend here ("job", SCM_RIGHTS). Its pages,
//     a PDF, go to the line and on to the app, whose computer opens its own
//     print window; the backend hears what became of them.
//   - Send to: Files (and only Files: its D-Bus caller is checked) names
//     files; they're looked at in a thread of their own (a drive whose server
//     went away never stops the shell) and opened here when it's their turn,
//     the person's own regular files only, never through /proc's links
//     (remotechecks.h), and go to that computer's Downloads.
//
// Both go to the line on a socket of its own ("print-out", carry::back in
// src/remote/line/src/carry.rs), one at a time, copied by a thread of their
// own so the shell never waits on the line; the line gets bytes, never a
// file or a path. Nothing goes, or keeps going, while this Zirah is locked.
#include <QDBusMessage>
#include <QHash>
#include <QJsonArray>
#include <QObject>
#include <QString>
#include <QStringList>

#include <memory>

class QSocketNotifier;
class QTimer;
class Courier;

class RemotePrint : public QObject
{
    Q_OBJECT
public:
    static RemotePrint *instance();

    // Connection `id` is live in see and use and its app takes pages
    // (`print`) or files (`send`): `fd` is the shell's end of the line's
    // print-out socket (taken here); `computer` the app's computer's name
    void start(const QString &id, int fd, const QString &computer, bool print, bool send);
    void ended(const QString &id);
    // The Zirah's rules turned printing or Send to off while it's live: that
    // one goes now (its printer, or its place in Send to), the other stays
    void limit(const QString &id, bool print, bool send);

    // For Files (checked by the caller): [{"id", "name"}] of the computers
    // files may be sent to now
    QJsonArray computers() const;
    // Those files to that computer: JSON {"sent": n, "skipped": [{"name",
    // "why"}]} or {"error": why} (why: gone, locked, many, none, slow), for
    // @call. Returned at once when it's an error before anything is looked
    // at; else "" and the answer goes to @call once the files were looked at
    // (in a thread: 3 s a file at most, 10 s in all)
    QString sendTo(const QString &id, const QStringList &paths, const QDBusMessage &call);

    // Public for the tests: the printer's name as it's shown, "On <computer>"
    static QString printerName(const QString &computer);

    struct Result {
        bool print = false;
        bool ok = false;
        QString why;      // locked, gone, room, big, short, busy, off, error, cancelled; late: "off"
                          // was said, then the app said it had it whole (the review's low 3)
        QString name;     // the file's name, or the job's title
        qint64 bytes = 0;
        quint64 batch = 0;
        int pages = -1;   // a print's pages, as its PDF says them (-1: it doesn't say plainly)
        bool afterOff = false;   // ok, and the app's word came after its part was turned off
    };

signals:
    // One went, or didn't (for the company's log: what and how big, never what's in it)
    void went(const QString &id, bool print, bool ok, qint64 bytes, int pages);
    // One said not to have gone (its part turned off as it finished) that the app had whole after all
    void arrivedAfterOff(const QString &id, bool print, qint64 bytes, int pages);
    void computersChanged();

private:
    explicit RemotePrint(QObject *parent);
    // now false: the rules turned both parts off, the connection goes on
    void ended(const QString &id, bool now);
    struct Batch {
        int total = 0, done = 0, failed = 0;
        qint64 bytes = 0;
        QStringList names;     // the first three that went
        QString firstWhy;      // why the first that didn't go didn't
        uint note = 0;         // its "Sending…" notification, replaced at the end
        QTimer *slow = nullptr;
    };
    struct Conn {
        std::shared_ptr<Courier> courier;
        QString computer;
        bool print = false, send = false;
        int helper = -1;                    // zirah-remote-printer's connection
        QSocketNotifier *helperRead = nullptr;
        QString queue;                      // CUPS's name for its printer, once made
        QHash<quint64, Batch> batches;
    };
    struct Look;
    struct Asked {
        std::shared_ptr<Look> look;
        QString id;
        QStringList paths;
        QDBusMessage call;
        qint64 started = 0;
    };
    void looked(quint64 key);
    QString queueLooked(const QString &id, const QStringList &paths, const Look &look);
    void fromHelper(const QString &id);
    void done(const QString &id, const Result &r);
    void notifyBatch(const QString &id, quint64 batch, bool final);
    void watchLock();

    QHash<QString, Conn> m_conns;
    QTimer *m_lock = nullptr;
    quint64 m_nextBatch = 0;
    QHash<quint64, Asked> m_asked;          // SendTo calls whose files are being looked at
    QTimer *m_looking = nullptr;
    quint64 m_nextLook = 0;
    friend class Courier;
};
