#pragma once
// Recording, for QML: what to record and how (kept in ~/.config/zirah/
// recorder.json), the state (idle, countdown, recording, paused, saving),
// the time and bytes so far, a live level meter (peak and RMS in dBFS for
// each channel, about 30 times a second, and a clip warning), the live
// waveform, markers, and recordings a crash left unfinished.
//
// Sound comes from Capture (PipeWire's thread) and goes, through a queue, to
// a FileWriter on a thread of its own, into NAME.part in
// ~/.local/share/zirah/recorder/recording; Done remuxes it into
// ~/Music/Recordings with tags and the markers as chapters (edits.h).
//
// Recording this computer's sound asks first (the card "Record the sound
// this computer plays?"): just this time, or always (remembered).
#include "basics.h"
#include "presets.h"

#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

#include <atomic>
#include <memory>
#include <mutex>

namespace Rec
{
class Capture;
class EncodeWorker;

class Recorder : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Recorder)
    QML_SINGLETON
    Q_PROPERTY(QString state READ state NOTIFY stateChanged)                 // idle, countdown, recording, paused, saving
    Q_PROPERTY(bool busy READ busy NOTIFY stateChanged)                      // a recording is under way (or saving)
    Q_PROPERTY(bool listening READ listening WRITE setListening NOTIFY listeningChanged)   // the meter before Record
    // What to record: input (a source), computer (this computer's sound), both
    Q_PROPERTY(QString mode READ mode WRITE setMode NOTIFY settingsChanged)
    Q_PROPERTY(QString input READ input WRITE setInput NOTIFY settingsChanged)              // node.name; "" = the default
    Q_PROPERTY(double inputGainDb READ inputGainDb WRITE setInputGainDb NOTIFY settingsChanged)        // −20 … +20
    Q_PROPERTY(double computerGainDb READ computerGainDb WRITE setComputerGainDb NOTIFY settingsChanged)
    Q_PROPERTY(QString quality READ quality WRITE setQuality NOTIFY settingsChanged)        // voice, smallest, music, lossless
    Q_PROPERTY(QString kind READ kind WRITE setKind NOTIFY settingsChanged)                 // opus, m4a, flac, wav
    Q_PROPERTY(QString preset READ preset NOTIFY settingsChanged)                           // presets.h id, from the two
    Q_PROPERTY(QString presetLabel READ presetLabel NOTIFY settingsChanged)                 // "Voice · Opus 24 kbit/s"
    Q_PROPERTY(bool countdown READ countdown WRITE setCountdown NOTIFY settingsChanged)     // three seconds before starting
    Q_PROPERTY(bool monitor READ monitor WRITE setMonitor NOTIFY settingsChanged)           // hear it in headphones
    Q_PROPERTY(bool keepOnLock READ keepOnLock WRITE setKeepOnLock NOTIFY settingsChanged)  // go on when the screen locks
    Q_PROPERTY(bool computerSoundAlways READ computerSoundAlways WRITE setComputerSoundAlways NOTIFY settingsChanged)
    Q_PROPERTY(bool needsConsent READ needsConsent NOTIFY consentChanged)                   // the card shows
    Q_PROPERTY(QString consentFor READ consentFor NOTIFY consentChanged)                    // the mode asked for
    Q_PROPERTY(int countdownLeft READ countdownLeft NOTIFY stateChanged)
    Q_PROPERTY(QString sourceLabel READ sourceLabel NOTIFY settingsChanged)                 // "Built-in microphone + this computer's sound"
    Q_PROPERTY(double elapsed READ elapsed NOTIFY timeChanged)                              // seconds recorded
    Q_PROPERTY(QString elapsedText READ elapsedText NOTIFY timeChanged)                     // "14:32.6"
    Q_PROPERTY(qint64 bytes READ bytes NOTIFY timeChanged)
    Q_PROPERTY(QString statusText READ statusText NOTIFY timeChanged)                       // "1.9 MB so far · about 8 MB an hour · room for 10,700 hours"
    Q_PROPERTY(QVariantList peakDb READ peakDb NOTIFY meterChanged)                         // per channel, −90 … 0
    Q_PROPERTY(QVariantList rmsDb READ rmsDb NOTIFY meterChanged)
    Q_PROPERTY(double level READ level NOTIFY meterChanged)                                 // the loudest channel's peak
    Q_PROPERTY(bool clipping READ clipping NOTIFY meterChanged)                             // too loud in the last second and a half
    Q_PROPERTY(QVariantList markers READ markers NOTIFY markersChanged)                     // [{name, time}]
    Q_PROPERTY(QString currentPath READ currentPath NOTIFY stateChanged)                    // where it will be saved
    Q_PROPERTY(QString currentName READ currentName NOTIFY stateChanged)
    Q_PROPERTY(QString message READ message NOTIFY messageChanged)                          // e.g. the microphone went away
    Q_PROPERTY(QString lastRecording READ lastRecording NOTIFY saved)
    Q_PROPERTY(QVariantList leftovers READ leftovers NOTIFY leftoversChanged)               // [{path, name, size, sizeText, duration}]

  public:
    static Recorder *instance();
    static Recorder *create(QQmlEngine *, QJSEngine *);
    ~Recorder() override;

    QString state() const { return m_state; }
    bool busy() const { return m_state != QLatin1String("idle"); }
    bool listening() const { return m_listening; }
    void setListening(bool on);
    QString mode() const { return m_mode; }
    void setMode(const QString &mode);
    QString input() const { return m_input; }
    void setInput(const QString &name);
    double inputGainDb() const { return m_inputGainDb; }
    void setInputGainDb(double db);
    double computerGainDb() const { return m_computerGainDb; }
    void setComputerGainDb(double db);
    QString quality() const { return m_quality; }
    void setQuality(const QString &q);
    QString kind() const { return m_kind; }
    void setKind(const QString &k);
    QString preset() const;
    QString presetLabel() const;
    bool countdown() const { return m_countdown; }
    void setCountdown(bool on);
    bool monitor() const { return m_monitor; }
    void setMonitor(bool on);
    bool keepOnLock() const { return m_keepOnLock; }
    void setKeepOnLock(bool on);
    bool computerSoundAlways() const { return m_computerAlways; }
    void setComputerSoundAlways(bool on);
    bool needsConsent() const { return !m_consentFor.isEmpty(); }
    QString consentFor() const { return m_consentFor; }
    int countdownLeft() const { return m_countdownLeft; }
    QString sourceLabel() const;
    double elapsed() const;
    QString elapsedText() const;
    qint64 bytes() const { return m_bytes; }
    QString statusText() const;
    QVariantList peakDb() const { return m_peakDb; }
    QVariantList rmsDb() const { return m_rmsDb; }
    double level() const;
    bool clipping() const { return m_clipping; }
    QVariantList markers() const { return markersToVariant(m_markers); }
    QString currentPath() const { return m_finalPath; }
    QString currentName() const;
    QString message() const { return m_message; }
    QString lastRecording() const { return m_last; }
    QVariantList leftovers() const { return m_leftovers; }

    // Record: starts (after the countdown if on) or resumes
    Q_INVOKABLE void record();
    Q_INVOKABLE void pause();
    Q_INVOKABLE void resume();
    Q_INVOKABLE void togglePause();
    // Done: the file is finished and saved
    Q_INVOKABLE void stop();
    // Cancel the countdown
    Q_INVOKABLE void cancel();
    Q_INVOKABLE void addMarker(const QString &name = {});
    Q_INVOKABLE void renameMarker(int index, const QString &name);
    Q_INVOKABLE void removeMarker(int index);
    // The computer-sound card: allow (or only the microphone), and whether always
    Q_INVOKABLE void answerConsent(bool allow, bool always);
    Q_INVOKABLE void clearMessage();
    // Unfinished recordings a crash left
    Q_INVOKABLE void findLeftovers();
    Q_INVOKABLE bool recover(const QString &partPath);
    Q_INVOKABLE void discardLeftover(const QString &partPath);

    // The live waveform's peaks so far (basics.h), for Waveform
    QByteArray livePeaks() const { return m_live; }
    // Tests: wait until saving has finished
    bool waitUntilIdle(int timeoutMs);
    // Screenshots: a made-up recording in progress
    void setDemo(const QString &state, double elapsed, qint64 bytes, const Markers &markers, const QByteArray &peaks,
                 const QVariantList &peakDb);

  signals:
    void stateChanged();
    void listeningChanged();
    void settingsChanged();
    void consentChanged();
    void timeChanged();
    void meterChanged();
    void markersChanged();
    void messageChanged();
    void leftoversChanged();
    void livePeaksChanged();             // more peaks arrived
    void saved(const QString &path);
    void failed(const QString &why);

  private slots:
    // The screen locked (logind's Lock): pauses unless "Keep recording when
    // the screen locks" is on
    void sessionLocked();

  private:
    explicit Recorder(QObject *parent = nullptr);
    void load();
    void save();
    void setState(const QString &s);
    void setMessage(const QString &m);
    bool allowedComputer() const;
    bool startCapture(QString *error);
    void stopCapture();
    void restartListening();
    void begin();
    void finishSaving();
    void sourceLost(const QString &why);
    void tick();
    void writeSidecar();
    int recordChannels() const;
    int recordBits() const;

    QString m_state = QStringLiteral("idle");
    bool m_listening = false;
    QString m_mode = QStringLiteral("input"), m_input, m_quality = QStringLiteral("voice"), m_kind = QStringLiteral("opus");
    double m_inputGainDb = 0, m_computerGainDb = 0;
    bool m_countdown = false, m_monitor = false, m_keepOnLock = true, m_computerAlways = false, m_computerThisTime = false;
    QString m_consentFor;
    int m_countdownLeft = 0;
    QTimer m_countdownTimer, m_tick, m_clipHold;
    QString m_message, m_last;
    QVariantList m_leftovers;

    // The recording in progress
    std::unique_ptr<Capture> m_capture;
    std::unique_ptr<EncodeWorker> m_worker;
    QString m_finalPath, m_partPath, m_presetId;
    int m_channels = 1;
    QDateTime m_started;
    Markers m_markers;
    QByteArray m_live;
    qint64 m_bytes = 0;
    double m_demoElapsed = -1;

    // Shared with PipeWire's thread
    std::mutex m_lock;                   // writing, the peak maker, the meter's sums
    bool m_writing = false;
    std::atomic<qint64> m_frames{0};
    PeakMaker m_peaks;
    QByteArray m_newPeaks;
    int m_meterCount = 0;
    float m_meterPeak[2] = {0, 0};
    double m_meterSum[2] = {0, 0};
    bool m_meterClip = false;

    QVariantList m_peakDb, m_rmsDb;
    bool m_clipping = false;
};
}
