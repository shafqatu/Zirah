// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Start-up (board DoctorMain, startup()) in front of QML (StartupCheck): how
// long the starts took (core/starts.h keeps one note per start), what took
// long, the drives a start waits for, and the apps that start at sign-in.
//
// The sign-in switches are Control Panel › Software's own (common/autostart.h):
// switching one off is an entry in the Doctor's log, and Undo there turns it
// back on. "Don't wait for it" adds nofail to that drive's line in /etc/fstab,
// through zirah-doctor-helper and pkexec (org.zirah.doctor.policy); the log's
// Undo takes it out again.
//
//   latest   { title, text, total, seconds, part, steps: [{key, name, ms, text, hue}], stillStarting }
//   history  the last ten, oldest first: [{seconds, day, slow}]
//   slower   "Slower since 14 Dec, when Chat app was set to start at sign-in." (or how they compare)
//   apps     the sign-in apps: [{file, appId, icon, name, where, cost, costMs, on, box, system}]
//   waits    drives that slowed the start: [{id, mount, name, host, title, text, seconds}]
//   slowest  what took longest: [{unit, words, ms, text, share}]
#include "area.h"
#include "autostart.h"
#include "starts.h"

#include <QJsonArray>
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>

class StartupCheck : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(StartupCheck)
    QML_SINGLETON
    Q_PROPERTY(bool known READ known NOTIFY changed)
    Q_PROPERTY(bool reading READ reading NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QVariantMap latest READ latest NOTIFY changed)
    Q_PROPERTY(QVariantList history READ history NOTIFY changed)
    Q_PROPERTY(QString slower READ slower NOTIFY changed)
    Q_PROPERTY(bool gotSlower READ gotSlower NOTIFY changed)
    Q_PROPERTY(QVariantList apps READ apps NOTIFY changed)
    Q_PROPERTY(int appsOn READ appsOn NOTIFY changed)
    Q_PROPERTY(QVariantList waits READ waits NOTIFY changed)
    Q_PROPERTY(QVariantList slowest READ slowest NOTIFY changed)
public:
    explicit StartupCheck(QObject *parent);
    static StartupCheck *instance();
    static StartupCheck *create(QQmlEngine *, QJSEngine *) { return instance(); }

    bool known() const { return !m_starts.isEmpty(); }
    bool reading() const { return m_reading; }
    bool busy() const { return m_busy; }
    QVariantMap latest() const { return m_latest; }
    QVariantList history() const { return m_history; }
    QString slower() const { return m_slowerText; }
    bool gotSlower() const { return m_slower.count > 0; }
    QVariantList apps() const { return m_apps; }
    int appsOn() const;
    QVariantList waits() const { return m_waits; }
    QVariantList slowest() const { return m_slowest; }

    /** Reads the starts kept (and this one, if the note isn't written yet), the drives and the sign-in apps. */
    Q_INVOKABLE void refresh();
    /** A sign-in app on or off for this person (Control Panel › Software's switch). */
    Q_INVOKABLE void setOn(const QString &file, bool on);
    /** "Don't wait for it": the start no longer waits for this network drive. */
    Q_INVOKABLE void waitLess(const QString &mount);

    void checkUp() override;
    void stopCheckUp() override;
    /** wait-less:MOUNT, off:FILE, on:FILE */
    void act(const QString &name) override;
    void refreshGlance() override;

signals:
    void changed();

private:
    struct Read
    {
        QJsonArray starts;
        bool stillStarting = false;
        QList<doctor::starts::LogEvent> log;
        QList<doctor::starts::Mount> fstab;
        QList<zirah::autostart::Entry> entries;
        QHash<QString, QString> descriptions;   // unit → systemd's Description
    };
    static Read readAll();
    void apply(const Read &r);
    void buildApps();
    QVariantList findings(QVariantList *fine) const;
    QString secondsText(qint64 ms) const;
    QString dayWords(qint64 when) const;

    QJsonArray m_starts;
    QList<zirah::autostart::Entry> m_entries;
    QList<doctor::starts::Mount> m_fstab;
    QList<doctor::starts::LogEvent> m_log;
    QHash<QString, QString> m_descriptions;
    doctor::starts::Slower m_slower;
    QVariantMap m_latest;
    QVariantList m_history, m_apps, m_waits, m_slowest;
    QString m_slowerText;
    bool m_reading = false, m_busy = false, m_checkWanted = false, m_stillStarting = false;
};
