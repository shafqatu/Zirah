#pragma once
// Zirah Remote for work: the clipboard both ways, the shell's side
// (src/remote/CONTRACT.md "Clipboard pictures and dropped files"). For each
// person let in to see and use, a socket to their screen's program (its fd 6;
// src/remotedesktop/media.h, clip::), with the line's framing (a u32 length,
// a kind, the body):
//
//   - What they copied on their computer comes here and goes on this
//     clipboard (ClipboardWatch: the shell's own data-control, the only one
//     here; apps see it when they paste), text or a PNG picture of a
//     sensible size, then "it's there" (kSet), so their ⌘V/Ctrl+V pastes it.
//   - What's copied here goes to them: text, or a picture. Never a copy
//     marked secret (Zirah Passwords, the keyring), a list of files (their
//     names mean nothing there), or anything while this Zirah is locked.
//
// Nothing is kept: not in clipboard history, not on disk.
#include <QByteArray>
#include <QHash>
#include <QObject>
#include <QString>

#include "remoteparts.h"

class QSocketNotifier;

class RemoteClip : public QObject
{
    Q_OBJECT
public:
    static RemoteClip *instance();

    // Connection `id` is live in see and use: its screen's program's end of
    // the clipboard's socket is `fd` (the shell's end, taken here)
    // (each way only if the rules let it: toHere, copies from the app to this
    // Zirah; fromHere, copies made here to the app)
    void start(const QString &id, int fd, bool toHere = true, bool fromHere = true);
    void ended(const QString &id);
    // The rules turned copying off one way (or both): from now, for this
    // connection; copies made here still waiting to go to it go too
    void turnOff(const QString &id, bool toHere, bool fromHere);

    // A copy from the app, as its screen's program passed it (u32 n, u8 what,
    // the copy): on this clipboard if it may be. Public for the tests
    static bool goodPicture(const QByteArray &png);

signals:
    // A copy went across (for the company's log: how many and how big, never
    // what): to this Zirah's clipboard (toHere), or to the app's; a picture or text
    void carried(const QString &id, bool toHere, bool picture, qint64 bytes);

private:
    explicit RemoteClip(QObject *parent);
    struct Conn {
        int fd = -1;
        QSocketNotifier *read = nullptr, *write = nullptr;
        remoteparts::ClipWays ways;   // (the ways the rules let, what came and what waits to go)
    };
    void readable(const QString &id);
    void writable(const QString &id);
    void put(const QString &id, const QByteArray &body);
    void copied(const QHash<QString, QByteArray> &data, bool secret);
    void send(const QString &id, uint8_t kind, const QByteArray &body);
    void drop(const QString &id);

    QHash<QString, Conn> m_conns;
    bool m_watching = false;
};
