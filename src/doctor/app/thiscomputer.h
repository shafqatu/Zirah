// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Zirah Doctor › This computer: "Will Zirah work on this computer?" (board
// PcCheck, 28 Dec 2026). Run from the install stick's Try Zirah (the guest,
// no administrator: the stick's polkit rule lets it keep the check on the
// stick and try an add-on), and again on an installed Zirah.
//
//   start(resume)  the minute by itself: /sys (core/pcread.h), then what the
//                  services say (iwd, BlueZ, PipeWire, zirah-updated, Install
//                  Zirah's disk list, the fingerprint service, Avahi, mokutil)
//   the six tries  speakers and the microphone (Hardware's tone and echo),
//                  the camera (Zirah Camera, then the person says), the
//                  touchpad (the page's pad), the keys on top (by what they
//                  do: light, sound, radios), sleep (Clocks' wake helper, 20 s)
//   longRun()      15 minutes of Wi-Fi kept busy with the router only (never
//                  the internet), its falls counted
//   doStep(id)     a step's button: addon:NAME (onto the stick, then a
//                  restart: the check goes on), radio-wifi, radio-bluetooth…
//   keep / forget / saveCopy / send
//                  the report: on the stick (zirah-doctor-helper check-keep),
//                  or ~/.local/state/zirah/doctor/check.json once installed;
//                  send opens the problem report window (zirah-problems --check),
//                  where nothing goes until the person presses Send
#include "pcdecide.h"
#include "pcread.h"
#include "onstick.h"

#include <QDBusVariant>
#include <QElapsedTimer>
#include <QObject>
#include <QPointer>
#include <QQmlEngine>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <functional>

class NetControl;
class BtControl;
class AudioControl;
class QLocalSocket;
class QProcess;

class ThisComputer : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ThisComputer)
    QML_SINGLETON
    // idle (not yet) | looking (the minute by itself) | tries | done
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(double progress READ progress NOTIFY changed)
    Q_PROPERTY(QString progressWords READ progressWords NOTIFY changed)
    // Each part (core/pcdecide.h) + name, icon, hue
    Q_PROPERTY(QVariantList parts READ parts NOTIFY changed)
    Q_PROPERTY(QVariantMap counts READ counts NOTIFY changed)
    Q_PROPERTY(QVariantMap headline READ headline NOTIFY changed)
    // {name, cpu, memory, gpu, wifi, chassis}
    Q_PROPERTY(QVariantMap computer READ computer NOTIFY changed)
    Q_PROPERTY(bool stick READ stick CONSTANT)
    // From a DVD ("disc") or Ventoy ("ventoy"): the report lives in memory, and an add-on can't be tried
    Q_PROPERTY(QString medium READ medium CONSTANT)
    Q_PROPERTY(QVariantMap tried READ tried NOTIFY changed)
    // "Checked 10:41 · 4 min 52 s · 6 of 6 tries done"
    Q_PROPERTY(QString checkedWords READ checkedWords NOTIFY changed)
    Q_PROPERTY(QString reportText READ reportText NOTIFY changed)
    // "" not kept | stick | home | failed
    Q_PROPERTY(QString kept READ kept NOTIFY changed)
    // A report from before: on an installed Zirah, the one the stick made ({made, fromStick, headline}); {} none
    Q_PROPERTY(QVariantMap earlier READ earlier NOTIFY changed)
    // The add-on a step tries: {name, state (none asking installing ready restarting bad on), progress 0–100, error, mb}
    Q_PROPERTY(QVariantMap addon READ addon NOTIFY changed)
    // "" | sleeping | woke | late | nosleep | error, and the words of an error
    Q_PROPERTY(QString sleepState READ sleepState NOTIFY changed)
    Q_PROPERTY(QString sleepWords READ sleepWords NOTIFY changed)
    Q_PROPERTY(int wifiBackSeconds READ wifiBackSeconds NOTIFY changed)   // after waking, -1 unknown
    // {running, minutes, secondsLeft, drops, longest, missed, batteryFrom, batteryTo, btOn, events: [{at, words, tone}]}
    Q_PROPERTY(QVariantMap longRun READ longRun NOTIFY changed)
    // The keys on top, while their try runs: [{id, icon, label, done}]
    Q_PROPERTY(QVariantList keys READ keys NOTIFY changed)
    Q_PROPERTY(bool keysRunning READ keysRunning NOTIFY changed)

public:
    explicit ThisComputer(QObject *parent = nullptr);
    ~ThisComputer() override;
    static ThisComputer *instance();
    static ThisComputer *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QString state() const { return m_state; }
    double progress() const;
    QString progressWords() const { return m_progressWords; }
    QVariantList parts() const { return m_parts; }
    QVariantMap counts() const { return pc::counts(m_parts); }
    QVariantMap headline() const { return pc::headline(m_parts); }
    QVariantMap computer() const;
    bool stick() const { return m_stick; }
    QString medium() const { return zirah::readOnlyStart(); }
    QVariantMap tried() const;
    QString checkedWords() const;
    QString reportText() const;
    QString kept() const { return m_kept; }
    QVariantMap earlier() const { return m_earlier; }
    QVariantMap addon() const { return m_addon; }
    QString sleepState() const { return m_sleepState; }
    QString sleepWords() const { return m_sleepWords; }
    int wifiBackSeconds() const { return m_wifiBack; }
    QVariantMap longRun() const;
    QVariantList keys() const { return m_keys; }
    bool keysRunning() const { return m_keysTick.isActive(); }

    /** --check / --resume (Welcome's strip and the guest's card), or the page's Check */
    Q_INVOKABLE void start(bool resume = false);
    /** A try's answer: speakers both|left|right|none; mic, camera, touchpad yes|no; keys "N/M"; "" undoes it */
    Q_INVOKABLE void answer(const QString &key, const QString &value);
    /** The tries are done (or skipped): the verdicts */
    Q_INVOKABLE void finishTries();
    Q_INVOKABLE void openCamera();
    Q_INVOKABLE void startKeys();
    Q_INVOKABLE void finishKeys();
    Q_INVOKABLE void testSleep();
    Q_INVOKABLE void startLongRun(int minutes = 15);
    Q_INVOKABLE void stopLongRun();
    /** A step's button (pcdecide.h: step.id) */
    Q_INVOKABLE void doStep(const QString &id);
    /** The add-on is on the stick: restart it, and the check goes on after */
    Q_INVOKABLE void restartForAddon();
    Q_INVOKABLE void keep();
    Q_INVOKABLE void forget();
    Q_INVOKABLE void saveCopy();
    Q_INVOKABLE void send();
    /** A part's name, as the page shows it */
    Q_INVOKABLE QString partName(const QString &key) const;

signals:
    void changed();

private slots:
    void onPortalSaved(uint response, const QVariantMap &results);
    void onAvahiItem(int iface, int protocol, const QString &name, const QString &type, const QString &domain, uint flags);
    void onUpdatesChanged();

private:
    void read();
    void ask();
    void askAddons();
    void askDisks();
    void askFingerprint();
    void askMok();
    void askPrinters();
    void readFreeDrivers();
    void readBattery();
    void answered(const QString &what);
    void decide();
    void keepSoon();
    void writeKept(bool quiet);
    void readEarlier();
    QString keptPath() const;
    void keysTick();
    void longTick();
    QString gateway() const;
    void withId(const std::function<void()> &then);
    int tookNow() const;

    bool m_stick = false;
    QString m_state = QStringLiteral("idle");
    QString m_progressWords;
    QSet<QString> m_waiting;          // what the minute still waits for
    int m_asked = 0;
    pc::Facts m_facts;
    pc::Live m_live;
    QVariantList m_parts;
    QElapsedTimer m_took;
    qint64 m_made = 0;
    int m_tookSecs = 0, m_tookBefore = 0;   // frozen once done; from before a restart
    QString m_id;                     // this computer's (common/checkid.h), from the helper
    QString m_kept;
    QVariantMap m_earlier;
    bool m_resumed = false;
    QVariantMap m_addon;
    QTimer m_addonPoll;

    QPointer<NetControl> m_net;
    QPointer<BtControl> m_bt;
    QPointer<AudioControl> m_audio;
    QTimer m_lookFor, m_keepSoon;

    // Avahi: printers and scanners nearby (the names, counted once)
    QSet<QString> m_printers, m_scanners;
    QStringList m_browsers;

    // Sleep
    QString m_sleepState, m_sleepWords;
    QPointer<QLocalSocket> m_wake;
    QByteArray m_wakeLine;
    int m_wifiBack = -1;
    QElapsedTimer m_since;

    // The keys: what each lamp, sound and radio was when it began
    QVariantList m_keys;
    QTimer m_keysTick;
    int m_light = -1, m_kbdLight = -1, m_volume = -1;
    bool m_muted = false, m_micMuted = false, m_wifiOff = false;

    // The long run
    QTimer m_longTick;
    QElapsedTimer m_longFor;
    int m_longMinutes = 0, m_longDrops = 0, m_longest = 0, m_missed = 0, m_batteryFrom = -1;
    bool m_longWasUp = true, m_btWasOn = true;
    QElapsedTimer m_downFor;
    QVariantList m_events;
    QPointer<QProcess> m_ping;
};
