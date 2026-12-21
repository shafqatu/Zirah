// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// zirah-virusd: org.zirah.Viruses on the system bus (../CONTRACT.md). It
// starts the fetch of ClamAV's list and follows it, and keeps what people lock
// away (store.h). It never looks into a file, has no network, and ends after a
// minute with nothing to do.
#include "store.h"

#include <QDBusContext>
#include <QDBusUnixFileDescriptor>
#include <QObject>
#include <QTimer>

#include <functional>

class Viruses : public QObject, protected QDBusContext
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Viruses1")

public:
    explicit Viruses(QObject *parent = nullptr);
    bool start();
    static int tidy();

public slots:
    QString Info();
    QString FetchList(bool force);
    void StopFetch();
    /** Takes the list away. Only once the add-on is gone (which an administrator allowed). */
    void RemoveList();
    QString LockAway(const QDBusUnixFileDescriptor &file, const QString &about);
    QString Away();
    QDBusUnixFileDescriptor PutBack(const QString &id);
    void DeleteNow(const QString &id);
    bool LetThrough(const QString &sha256);

signals:
    void Changed();

private:
    uint callerUid();
    void stay();                                              // not yet: somebody asked something
    void systemd(const QString &method, const QString &unit);
    void follow();                                            // how far the fetch is
    void authorize(const QString &action, const std::function<void(const QDBusMessage &, QDBusConnection)> &then);

    viruses::Store m_store;
    QTimer m_idle, m_follow;
    bool m_fetching = false, m_first = false;
    double m_fraction = -1;
    qint64 m_began = 0, m_lastForced = 0;
    QString m_error;
    int m_busy = 0;                                           // copies under way
};
