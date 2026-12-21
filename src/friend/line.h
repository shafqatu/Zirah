// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// zirah-friend-line, seen from its parent: the desktop (helped) or the window
// "Help a friend" (CONTRACT.md, "Pipes"). Starts it behind its walls, speaks its
// pipe, and lets through only what may come from the other side.
#include "friendwire.h"

#include <QJsonObject>
#include <QObject>
#include <QProcess>

class FriendLine : public QObject
{
    Q_OBJECT

public:
    explicit FriendLine(friendwire::From other, QObject *parent = nullptr);
    ~FriendLine() override;

    void start(const QJsonObject &how);          // {"do":"host"|"help", …}
    void say(const QJsonObject &message);        // to the other side
    void fileYes(int id, qint64 length);
    bool picture(quint32 msecs, const QByteArray &vp8);   // false: the line is behind, dropped
    void bytes(const QByteArray &piece);
    qint64 waiting() const { return m_process.bytesToWrite(); }
    void end();                                  // says goodbye; over() follows
    bool running() const { return m_process.state() != QProcess::NotRunning; }

signals:
    void told(const QJsonObject &what);          // {"is": …}, all but "said" and "over"
    void said(const QJsonObject &message);       // the other side's, checked
    void pictureCame(quint32 msecs, const QByteArray &vp8);
    void bytesCame(const QByteArray &piece);
    void over(const QString &why);               // once; "crashed" if it just went

private:
    void write(char kind, const QByteArray &body);
    void read();
    void heard(const QByteArray &json);
    void finish(const QString &why);
    static QProcess *program(QObject *parent);
    static void prepare(QProcess &p);

    QProcess m_process;
    friendwire::From m_other;
    QByteArray m_in;
    QString m_meeting;
    QJsonObject m_mailbox;     // open on the meeting point now
    bool m_over = false;
};
