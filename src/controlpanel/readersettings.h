#pragma once
// Control Panel › Accessibility › Screen reader (canvas board AccessibilityMore,
// step "Reader settings"): Zirah's own settings for the screen reader, kept
// in ~/.config/zirah/reader.json. The shell (src/shell/reader.cpp) starts
// Orca, turns these into Orca's settings and has Orca reload them when the
// file changes; turning the reader on and off is the pref "a11y.reader".
//
// reader.json: {"voice": {"name", "lang", "dialect", "variant", "label"},
//   "rate": 0–100, "pitch": 0–100, "key": "capslock" | "insert",
//   "typing": "letters" | "words" | "both" | "nothing",
//   "punctuation": "none" | "some" | "most" | "all", "panel": bool}
//
// The sample (the play button) and the list of voices come straight from
// speech-dispatcher (spd-say, and its Python client), which is in the
// add-on: before the add-on is here they are empty.
#include <QObject>
#include <QQmlEngine>
#include <QTimer>
#include <QVariantList>
#include <QVariantMap>

class QProcess;

class ReaderSettings : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ReaderSettings)
    QML_SINGLETON
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY changed)
    // The add-on is on this computer (/usr/libexec/zirah-orca)
    Q_PROPERTY(bool installed READ installed NOTIFY changed)
    // The shell's reader: off | getting | starting | on | stopping, and why not
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString error READ error NOTIFY changed)
    // While the add-on comes: how far, in % (0 before the first figure)
    Q_PROPERTY(int progress READ progress NOTIFY changed)
    // [{label, name, lang, dialect, variant}] from speech-dispatcher, the person's language first
    Q_PROPERTY(QVariantList voices READ voices NOTIFY voicesChanged)
    // The sample is playing
    Q_PROPERTY(bool playing READ playing NOTIFY playingChanged)
    // A braille display is plugged in (USB IDs BRLTTY knows), and BRLTTY isn't in Zirah
    Q_PROPERTY(QString braille READ braille NOTIFY changed)
    // The page is open: the shell is asked how its reader is every 2 s
    Q_PROPERTY(bool watching READ watching WRITE setWatching NOTIFY watchingChanged)

public:
    explicit ReaderSettings(QObject *parent = nullptr);
    QVariantMap settings() const { return m_settings; }
    bool installed() const;
    QString state() const { return m_state; }
    QString error() const { return m_error; }
    int progress() const { return m_progress; }
    QVariantList voices() const { return m_voices; }
    bool playing() const { return m_playing; }
    QString braille() const { return m_braille; }
    bool watching() const { return m_poll.isActive(); }
    void setWatching(bool on);

    Q_INVOKABLE void set(const QString &key, const QVariant &value);
    Q_INVOKABLE void playSample(const QString &text, const QString &english = QString());
    Q_INVOKABLE void refresh();
    Q_INVOKABLE void loadVoices();
    /** The voice's name in words: "English (UK) · male" */
    Q_INVOKABLE QString voiceLabel(const QVariantMap &voice) const;

signals:
    void changed();
    void voicesChanged();
    void playingChanged();
    void watchingChanged();

private:
    void read();
    void askShell();
    QString findBraille() const;

    QVariantMap m_settings;
    QString m_state = QStringLiteral("off"), m_error, m_braille;
    int m_progress = 0;
    QVariantList m_voices;
    bool m_playing = false;
    QProcess *m_sample = nullptr;
    QProcess *m_voiceProc = nullptr;
    QTimer m_poll;
};
