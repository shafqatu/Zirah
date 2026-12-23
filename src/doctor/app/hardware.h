// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// The repair shop's Hardware page (shop.h; board LendDesktop step 5): six
// tests that need no administrator.
//
//   battery   /sys/class/power_supply: health (what it holds of what it held new), its
//             cycles, and how long a charge lasts at the draw now (only while on battery)
//   keyboard  KeyTestWindow.qml: each key pressed lights on the drawn map; one that never
//             came, or came again by itself, sticks. The page hands the answer here
//   memory    core/memtest.h: the few hundred MB the system gives, patterns written and read
//             back, in a thread of its own
//   disk      the disk's own report (/run/zirah/disk-health.json, through HealthCheck)
//   screen    ScreenTestWindow.qml: the whole screen in plain colours; the shop says what it saw
//   sound     a tone on the left, then the right (pw-play), and an echo through the
//             microphone (pw-record, then pw-play), as Control Panel's microphone test does
//
// Each test: { done, tone (ok warn bad none), value ("61% health"), text (the line under
// it), … its own } — the tile's words, and what the shop's check-up keeps (shop.h).
#include <QObject>
#include <QProcess>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>

class HardwareTests : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Hardware)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY changed)    // + here, health, cycles, minutes
    Q_PROPERTY(QVariantMap keyboard READ keyboard NOTIFY changed)  // + stuck: [labels]
    Q_PROPERTY(QVariantMap memory READ memory NOTIFY changed)      // + running, fraction, tested, honest
    Q_PROPERTY(QVariantMap disk READ disk NOTIFY changed)
    Q_PROPERTY(QVariantMap screen READ screen NOTIFY changed)
    Q_PROPERTY(QVariantMap sound READ sound NOTIFY changed)        // + left, right, mic
    // The sound test as it goes: "" | left | right | listening | playing; the microphone's level, 0–1, a bar each 0.1 s
    Q_PROPERTY(QString soundStep READ soundStep NOTIFY soundChanged)
    Q_PROPERTY(QVariantList micBars READ micBars NOTIFY soundChanged)
    Q_PROPERTY(bool micHeard READ micHeard NOTIFY soundChanged)    // the last echo test recorded something
    Q_PROPERTY(bool soundTools READ soundTools CONSTANT)           // PipeWire's pw-play and pw-record are here
public:
    explicit HardwareTests(QObject *parent);
    ~HardwareTests() override;
    static HardwareTests *instance();
    static HardwareTests *create(QQmlEngine *, QJSEngine *) { return instance(); }

    QVariantMap battery() const { return m_battery; }
    QVariantMap keyboard() const { return m_keyboard; }
    QVariantMap memory() const;
    QVariantMap disk() const { return m_disk; }
    QVariantMap screen() const { return m_screen; }
    QVariantMap sound() const { return m_sound; }
    QString soundStep() const { return m_step; }
    QVariantList micBars() const { return m_bars; }
    bool micHeard() const { return m_heard; }
    bool soundTools() const;

    /** Reads the battery and the disk again; `keep`: as a test, written down */
    Q_INVOKABLE void refresh(bool keep = false);
    Q_INVOKABLE void startMemory();
    Q_INVOKABLE void stopMemory();
    /** The keyboard test's answer: the keys that never came and the ones that came by themselves (their labels), and how many keys there are */
    Q_INVOKABLE void keyboardDone(const QStringList &missed, const QStringList &repeating, int keys);
    /** The screen test's answer: did the shop see a dot of the wrong colour; the screen's pixels */
    Q_INVOKABLE void screenDone(bool deadPixels, int width, int height);
    /** A tone on one side: "left" or "right" */
    Q_INVOKABLE void playSide(const QString &side);
    /** Three seconds from the microphone, then played back */
    Q_INVOKABLE void echo();
    Q_INVOKABLE void stopSound();
    /** The sound test's answer */
    Q_INVOKABLE void soundDone(bool left, bool right, bool echoHeard);
    /** "E, D and N", in the language's own way */
    Q_INVOKABLE QString list(const QStringList &items) const;

signals:
    void changed();
    void soundChanged();
    void memoryFinished();

private:
    void readKept();
    void readBattery(bool keep);
    void readDisk(bool keep);
    void finishMemory();
    void setStep(const QString &step);
    void takeMic();
    void playBack();

    QVariantMap m_battery, m_keyboard, m_disk, m_screen, m_sound, m_memory;
    bool m_diskKeep = false;
    // the memory test
    std::atomic<bool> m_memStop{false};
    std::atomic<int> m_memPermille{0};
    bool m_memRunning = false;
    qint64 m_memBytes = 0;
    QTimer m_memTick;
    // the sound test
    QString m_step;
    QVariantList m_bars;
    bool m_heard = false;
    QByteArray m_recorded;
    QProcess m_record, m_play;
    QTimer m_recordFor;
};
