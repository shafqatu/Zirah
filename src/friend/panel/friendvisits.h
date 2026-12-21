// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Help from a friend in Control Panel (CONTRACT.md): its switch and addresses
// under Sharing, and the record of the last 30 days in Security Center. It
// only reads the record; what a friend changed is changed back by the desktop
// (org.zirah.Shell HelpPutBack), which wrote it down.
#include <QFileSystemWatcher>
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>

class FriendVisits : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // Newest first: friendhelp::Visit::view(), with day ("Today", "18 December") and clock ("15:04")
    Q_PROPERTY(QVariantList visits READ visits NOTIFY visitsChanged)
    Q_PROPERTY(bool apart READ apart NOTIFY settingsChanged)            // help between two homes
    Q_PROPERTY(QString meeting READ meeting NOTIFY settingsChanged)
    Q_PROPERTY(QString finder READ finder NOTIFY settingsChanged)
    Q_PROPERTY(bool ownMeeting READ ownMeeting NOTIFY settingsChanged)  // not Zirah's default
    Q_PROPERTY(bool ownFinder READ ownFinder NOTIFY settingsChanged)
    Q_PROPERTY(QString name READ name NOTIFY settingsChanged)

public:
    explicit FriendVisits(QObject *parent = nullptr);
    QVariantList visits() const { return m_visits; }
    bool apart() const { return m_apart; }
    QString meeting() const { return m_meeting; }
    QString finder() const { return m_finder; }
    bool ownMeeting() const;
    bool ownFinder() const;
    QString name() const { return m_name; }

    Q_INVOKABLE void refresh();
    Q_INVOKABLE void setApart(bool on);
    /** "" as the address: Zirah's own again. "" or why not. */
    Q_INVOKABLE QString setMeeting(const QString &address);
    Q_INVOKABLE QString setFinder(const QString &address);
    Q_INVOKABLE QString setName(const QString &name);
    Q_INVOKABLE void putBack(const QString &visit, int row);    // then said(), and visits
    Q_INVOKABLE void getHelp();
    Q_INVOKABLE void giveHelp();

signals:
    void visitsChanged();
    void settingsChanged();
    void said(const QString &problem);

private:
    QString save();

    QVariantList m_visits;
    bool m_apart = true;
    QString m_meeting, m_finder, m_name;
    QFileSystemWatcher m_watch;
    QTimer m_soon;
};
