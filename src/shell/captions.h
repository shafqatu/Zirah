#pragma once
// Live captions in the shell (canvas board AccessibilityMore, steps
// "Captions" and "Hearing"; docs/design.md, "Live captions"): while
// Accessibility › Hearing's switch is on (pref a11y.captions), the shell runs
// zirah-captions-listen (src/captions), which records the computer's sound
// (or, if the person chose it, the microphone) and streams it into a walled
// whisper.cpp engine; the words come back here and are drawn in the caption
// bar (CaptionsBar.qml); the top bar shows them as the recording light's
// "Sound · Live captions" (the listener records the computer's sound).
// Nothing is kept: the last finished line and the one being spoken.
//
// Also here, from the same page: mono sound (pref a11y.mono), PipeWire's
// output in use taking one channel, which it plays on both sides.
//
// Settings that aren't prefs live in ~/.config/zirah/captions.json (source,
// model, text size, where the bar is), written by this and by Control Panel.
#include <QObject>
#include <QProcess>
#include <QTimer>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QFileSystemWatcher;

class LiveCaptions : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Captions)
    QML_SINGLETON
    Q_PROPERTY(bool on READ on NOTIFY changed)
    // off, needs-model (not downloaded yet), starting, listening, error
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    Q_PROPERTY(QString source READ source NOTIFY changed)        // output | mic
    Q_PROPERTY(QString model READ model NOTIFY changed)          // base.en, tiny.en, base, tiny
    Q_PROPERTY(QString app READ app NOTIFY changed)              // the app playing sound, or ""
    Q_PROPERTY(QString previous READ previous NOTIFY textChanged)   // the last finished line
    Q_PROPERTY(QString current READ current NOTIFY textChanged)     // what is being said
    Q_PROPERTY(QString size READ size NOTIFY changed)            // S, M, L
    // Where the bar is: {x, y (from the bottom), w}; x < 0 is centred
    Q_PROPERTY(QVariantMap bar READ bar NOTIFY changed)

public:
    explicit LiveCaptions(QObject *parent = nullptr);
    ~LiveCaptions() override;

    bool on() const { return m_on; }
    QString state() const;
    QString error() const { return m_error; }
    QString source() const { return m_source; }
    QString model() const;
    QString app() const { return m_app; }
    QString previous() const { return m_previous; }
    QString current() const { return m_current; }
    QString size() const { return m_size; }
    QVariantMap bar() const { return m_bar; }

    Q_INVOKABLE void setSource(const QString &source);
    Q_INVOKABLE void cycleSize();
    Q_INVOKABLE void setBar(int x, int y, int w);
    Q_INVOKABLE void turnOff();
    Q_INVOKABLE void retry();
    Q_INVOKABLE void openSettings();

signals:
    void changed();
    void textChanged();

private:
    void readSettings();
    void writeSettings();
    void followPrefs();
    void start();
    void stop();
    void readListener();
    bool modelPresent(const QString &id) const;
    QString language() const;
    void applyMono();

    bool m_on = false;
    bool m_mono = false;
    QString m_source = QStringLiteral("output");
    QString m_model;          // the chosen one, or "" for the best one present
    QString m_size = QStringLiteral("M");
    QVariantMap m_bar;
    QString m_error, m_app, m_previous, m_current;
    bool m_ready = false;
    int m_tries = 0;
    QProcess *m_listener = nullptr;
    QByteArray m_pending;
    QTimer m_retry, m_modelCheck, m_monoCheck;
    QTimer m_fade;            // lines nobody added to for a while go

    QFileSystemWatcher *m_watch = nullptr;
    QString m_monoSink;       // the output mono sound was last applied to
    QString m_monoSinkKey;    // …and its PipeWire id ("name#id"), so it's done once
    QString m_picture;        // the state shown in a picture of the shell (no engine)
};
