// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once
// Read aloud (docs/design.md, "Read aloud"; canvas "Voice typing & read
// aloud", board "Read aloud"): select text and press Super+R (or right-click ›
// Read aloud in Zirah's apps) and the desktop reads it, sentence by sentence,
// with a card at the bottom (back, pause, next, how far, speed, the voice)
// and the violet "Reading aloud" light in the top bar. Zirah's apps hand their
// text over D-Bus and follow along (the sentence tinted, the word marked).
//
// The sound is made by the walled engine (src/readaloud) and played by
// zirah-read-play, which this runs; the text goes only there, and nothing of
// it is kept. Natural voices (Piper) for the languages that have one,
// downloaded in Control Panel › Voice typing & reading; eSpeak NG's for the rest.
#include <QHash>
#include <QList>
#include <QObject>
#include <QPointer>
#include <QProcess>
#include <QString>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;
class ReadAloud;

// org.zirah.Shell.ReadAloud at /org/zirah/Shell/ReadAloud: Zirah's apps
// hand over the text of a page (or the selection) and follow the reading
class ReadAloudBus : public QObject
{
    Q_OBJECT
    Q_CLASSINFO("D-Bus Interface", "org.zirah.Shell.ReadAloud")
  public:
    explicit ReadAloudBus(ReadAloud *r);
  public slots:
    /** Reads TEXT from the sentence at FROM (a place in it, in UTF-16 units);
     *  the number its Reached and Ended signals carry, 0 if it can't */
    uint Read(const QString &text, int from);
    void Stop();
    /** Control Panel's sample: one sentence in VOICE ("" the language's own) */
    void Sample(const QString &voice, const QString &language);
  signals:
    /** The sentence being read (START, END) and its word (-1 until known), in TEXT's places */
    void Reached(uint id, int start, int end, int wordStart, int wordEnd);
    void Ended(uint id);
    /** Super+R: a Zirah app whose text box has the keyboard reads its own text
     *  (Read, so its words are marked); otherwise the shell takes the selection */
    void Wanted();

  private:
    ReadAloud *m_r;
};

class ReadAloud : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ReadAloud)
    QML_SINGLETON
    // off | taking (the card reads the selection) | starting | reading | paused |
    // nothing (no text was selected) | no-voice | error
    Q_PROPERTY(QString state READ state NOTIFY changed)
    Q_PROPERTY(QString why READ why NOTIFY changed)
    Q_PROPERTY(int sentence READ sentence NOTIFY progressChanged)     // 1-based
    Q_PROPERTY(int sentences READ sentences NOTIFY progressChanged)
    Q_PROPERTY(int secondsLeft READ secondsLeft NOTIFY progressChanged)
    Q_PROPERTY(double progress READ progress NOTIFY progressChanged)
    Q_PROPERTY(bool talking READ talking NOTIFY progressChanged)
    Q_PROPERTY(QString speed READ speed NOTIFY changed)               // "1.25"
    Q_PROPERTY(QStringList speeds READ speeds CONSTANT)
    Q_PROPERTY(QString language READ language NOTIFY changed)        // found in the text
    Q_PROPERTY(QString languageName READ languageName NOTIFY changed)
    Q_PROPERTY(QString voice READ voice NOTIFY changed)
    Q_PROPERTY(QString voiceLabel READ voiceLabel NOTIFY changed)
    // The language's voices: {id, label, natural, here}
    Q_PROPERTY(QVariantList voices READ voices NOTIFY changed)
    // The words being said, for the card when the text isn't in a Zirah app
    Q_PROPERTY(QString saying READ saying NOTIFY progressChanged)

  public:
    explicit ReadAloud(QObject *parent = nullptr);
    ~ReadAloud() override;
    static ReadAloud *instance();
    static ReadAloud *create(QQmlEngine *, QJSEngine *);

    QString state() const { return m_state; }
    QString why() const { return m_why; }
    int sentence() const { return m_at + 1; }
    int sentences() const { return int(m_sentences.size()); }
    int secondsLeft() const;
    double progress() const;
    bool talking() const { return m_state == QLatin1String("reading") && m_playing >= 0; }
    QString speed() const;
    QStringList speeds() const;
    QString language() const { return m_language; }
    QString languageName() const;
    QString voice() const { return m_voice; }
    QString voiceLabel() const;
    QVariantList voices() const;
    QString saying() const;

    /** Super+R: the card takes the keyboard for a moment, to read the selection */
    Q_INVOKABLE void readSelection();
    /** The card has the keyboard: the selection (or what was copied) is read */
    Q_INVOKABLE void takeSelection();
    /** Reads TEXT from the sentence at FROM; for an app over D-Bus, the number its signals carry */
    uint read(const QString &text, int from = 0, bool fromApp = false);
    Q_INVOKABLE void togglePause();
    Q_INVOKABLE void next();
    Q_INVOKABLE void back();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void setSpeed(const QString &speed);
    Q_INVOKABLE void setVoice(const QString &id);
    Q_INVOKABLE void openSettings();
    /** Control Panel's sample: a sentence in that voice ("" for the language's own) */
    Q_INVOKABLE void sample(const QString &voice, const QString &language);

    /** The voices for a language Zirah lists (natural ones, here or not), and eSpeak NG's name */
    static QVariantList voicesFor(const QString &language);
    static QString chosenVoice(const QString &language);
    static QString findLanguage(const QString &text, const QStringList &theirs);

  signals:
    void changed();
    void progressChanged();
    void wantKeyboard(bool want);
    void reached(uint id, int start, int end, int wordStart, int wordEnd);
    void ended(uint id);

  private:
    struct Sentence {
        int start = 0, end = 0;           // in m_text
        QList<QPair<int, int>> words;     // in m_text
        double seconds = 0;
    };
    void setState(const QString &state, const QString &why = QString());
    void split();
    void startPlayer();
    void stopPlayer();
    void sendAhead();
    void readPlayer();
    void playerGone();
    void restartAt(int sentence);
    void finish();

    QString m_state = QStringLiteral("off");
    QString m_why;
    QString m_text;
    QString m_language;
    QString m_voice;
    QList<Sentence> m_sentences;
    int m_at = 0;          // the sentence being read (or next)
    int m_sent = 0;        // sentences handed to the player
    int m_playing = -1;    // the sentence being heard
    int m_word = -1;
    uint m_id = 0;         // the app's reading, or 0
    uint m_nextId = 0;
    bool m_paused = false;
    bool m_wantSelection = false;
    bool m_sampling = false;
    double m_secondsPerChar = 0.075;
    QProcess *m_player = nullptr;
    QByteArray m_out;
    QTimer m_lockWatch;
};
