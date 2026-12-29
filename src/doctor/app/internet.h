// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Internet, sound and printers (board DoctorAround › Internet) in front of
// QML (NetCheck). check() walks the chain on a worker thread, link by link,
// and stops where it breaks (core/netcheck.h says which link and what to do):
//
//   link      the card's own files (/sys/class/net) and nl80211 (the signal)
//   router    its ARP entry, then a knock on its port 53 or 80 (a refusal is an answer)
//   internet  a knock on 9.9.9.9 or 1.1.1.1, port 443, by number: no name, no data sent
//   names     systemd-resolved asked for zirah.org (getaddrinfo when resolved isn't there)
//   VPN       Security1.Net() when one is in use
//
// Nothing is knocked on unless the Internet page asks (check(), "Check again")
// or the check-up runs. Sound is read only while the page shows it (watch(true)
// makes the sound reader, watch(false) lets it go); the microphone's level only
// while "Test the mic" runs, a few seconds.
//
//   verdict   { tone, title, text, stuck, lines: [..], action, button }
//   nodes     [{ key, icon, name, note, tone }]
//   sound     { tone, pill, text, micText, output, volume, muted, mic, micMuted }  (core soundWords)
//   printers  { tone, pill, text, name, printers: [{ name, state, jobs, isDefault, reason }] }
#include "area.h"

#include <QPointer>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <functional>
#include <memory>

class AudioControl;

class NetCheck : public DoctorArea
{
    Q_OBJECT
    QML_NAMED_ELEMENT(NetCheck)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap verdict READ verdict NOTIFY changed)
    Q_PROPERTY(QVariantList nodes READ nodes NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    Q_PROPERTY(QString progress READ progressWords NOTIFY changed)
    Q_PROPERTY(qint64 checkedAt READ checkedAt NOTIFY changed)        // ms; 0: not knocked on yet
    Q_PROPERTY(QVariantMap sound READ sound NOTIFY soundChanged)
    Q_PROPERTY(bool soundHere READ soundHere NOTIFY soundChanged)      // the sound reader is up
    Q_PROPERTY(bool micTesting READ micTesting NOTIFY soundChanged)
    Q_PROPERTY(QVariantList micLevels READ micLevels NOTIFY micChanged) // the last few levels, 0–1
    Q_PROPERTY(QVariantMap printers READ printers NOTIFY changed)
    Q_PROPERTY(bool printersRead READ printersRead NOTIFY changed)
public:
    explicit NetCheck(QObject *parent);
    static NetCheck *instance();
    static NetCheck *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantMap verdict() const { return m_verdict; }
    QVariantList nodes() const { return m_nodes; }
    bool busy() const { return m_busy; }
    QString progressWords() const { return m_progress; }
    qint64 checkedAt() const { return m_checkedAt; }
    QVariantMap sound() const { return m_sound; }
    bool soundHere() const;                      // (in internet.cpp: AudioControl is only declared here)
    bool micTesting() const { return m_micTesting; }
    QVariantList micLevels() const { return m_micLevels; }
    QVariantMap printers() const { return m_printers; }
    bool printersRead() const { return m_printersRead; }

    /** Walks the chain now (the page's "Check again"). */
    Q_INVOKABLE void check();
    /** The Internet page, while it's on the screen: sound is read only then. */
    Q_INVOKABLE void watch(bool on);
    Q_INVOKABLE void testSound();
    /** The microphone's level for a few seconds, then it stops by itself. */
    Q_INVOKABLE void testMic();

    void checkUp() override;
    void stopCheckUp() override;
    /** check: walk the chain again */
    void act(const QString &name) override;
    void refreshGlance() override;

signals:
    void changed();
    void soundChanged();
    void micChanged();

private:
    void walk(bool knock, bool forCheckUp);
    void readSound();
    void stopMic();
    bool m_busy = false, m_forCheckUp = false, m_knockAgain = false, m_micTesting = false, m_printersRead = false;
    QString m_progress, m_lastStuck;
    qint64 m_checkedAt = 0;
    QVariantMap m_verdict, m_sound, m_printers, m_fullGlance;
    QVariantList m_nodes, m_findings, m_fine;
    QVariantList m_micLevels;
    QPointer<AudioControl> m_audio;
    QTimer m_micStop, m_micTick;
    std::shared_ptr<std::atomic_bool> m_stop;
};
