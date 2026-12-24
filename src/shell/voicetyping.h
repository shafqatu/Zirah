#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Voice typing (docs/design.md, "Voice typing"; canvas "Voice typing & read
// aloud"): say it, and it is typed where the cursor is, on this computer only.
//
// START AND STOP: Ctrl twice (two taps of either Ctrl on their own, the
// compositor's key monitor, src/a11y-plugin), or Super+Y (Control Panel ›
// Keyboard › Shortcuts, "voice-typing"), the microphone key of the on-screen
// keyboard, "Start voice typing" in Zirah apps' right-click menus. Ctrl twice
// again, Esc or 8 s of quiet stop it; "Only while the key is held" listens
// while the second Ctrl is held. Never in password boxes, on the lock screen,
// or while a friend helps; with the microphone off in Privacy, never: the
// microphone isn't even opened then.
//
// LISTENING: the captions listener (zirah-captions-listen --for voice) as
// "Voice typing" (so the top bar's microphone light and Privacy's log show
// it), into the captions engine behind its own socket, which reads the sound
// its own way (src/captions/dictate.cpp). Its words being said show in the
// text box (Fcitx's preedit) and are typed at each pause (Typing::commit);
// where no input method reaches (X11 apps in boxes, virtual machines) the card
// shows them and they are pasted at the end. In a terminal nothing ever
// presses Enter. Nothing is written to disk.
//
// WHAT GETS TYPED (voice.typed): "heard" (Whisper's own words), "commands"
// (Zirah's plain rules: dictationrules.h) or "tidied" (those, then the
// professor's tidier version swapped in place, when the AI has a model).
// Undo takes the whole round out (after a swap, it brings back the plain one).
#include <QHash>
#include <QObject>
#include <QPoint>
#include <QPointer>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

#include <memory>

class QJSEngine;
class QJsonObject;
class QProcess;
class QQmlEngine;
class QTranslator;
class WayfireIpc;

class VoiceTyping : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(VoiceTyping)
    QML_SINGLETON
    // off | starting | listening | finishing | done | refused | needs-model | error
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // refused: password | friend | mic-off; error: what went wrong
    Q_PROPERTY(QString why READ why NOTIFY changed)
    // The language listened for: "en", its name ("English"), short ("EN"), and
    // "may be rough" (Afrikaans, Lithuanian, Swahili)
    Q_PROPERTY(QString language READ language NOTIFY changed)
    Q_PROPERTY(QString languageName READ languageName NOTIFY changed)
    Q_PROPERTY(QString languageShort READ languageShort NOTIFY changed)
    Q_PROPERTY(bool rough READ rough NOTIFY changed)
    // Every language offered: [{code, name, short, rough}]
    Q_PROPERTY(QVariantList languages READ languages CONSTANT)
    // The microphone's loudness, 0…1, ten times a second (the card's bars)
    Q_PROPERTY(double level READ level NOTIFY levelChanged)
    // The words to show on the card (where the text box can't show them)
    Q_PROPERTY(QString words READ words NOTIFY wordsChanged)
    Q_PROPERTY(bool cardWords READ cardWords NOTIFY changed)
    Q_PROPERTY(int count READ count NOTIFY changed)           // words typed this round
    Q_PROPERTY(QString target READ target NOTIFY changed)     // the app typed into ("Notes")
    Q_PROPERTY(bool terminal READ terminal NOTIFY changed)    // typed into a terminal
    Q_PROPERTY(bool canUndo READ canUndo NOTIFY changed)
    Q_PROPERTY(bool tidying READ tidying NOTIFY changed)      // the professor is tidying it
    Q_PROPERTY(bool tidied READ tidied NOTIFY changed)        // his version is in
    Q_PROPERTY(bool held READ held NOTIFY changed)            // listening while Ctrl is held
    // Where the card goes: beside the pointer, in the layout's points
    Q_PROPERTY(QPoint at READ at NOTIFY changed)

public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit VoiceTyping(QObject *parent);
    ~VoiceTyping() override;
    static VoiceTyping *instance();
    static VoiceTyping *create(QQmlEngine *, QJSEngine *);

    QString state() const { return m_state; }
    QString why() const { return m_why; }
    QString language() const;
    QString languageName() const;
    QString languageShort() const;
    bool rough() const;
    QVariantList languages() const;
    double level() const { return m_level; }
    QString words() const { return m_words; }
    bool cardWords() const { return m_cardWords; }
    int count() const;
    QString target() const { return m_target; }
    bool terminal() const { return m_terminal; }
    bool canUndo() const;
    bool tidying() const { return !m_tidyId.isEmpty(); }
    bool tidied() const { return m_tidied; }
    bool held() const { return m_held; }
    QPoint at() const { return m_at; }

    // Super+Y, the on-screen keyboard's key, the right-click menus
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void start();
    Q_INVOKABLE void stop();
    Q_INVOKABLE void undo();
    Q_INVOKABLE void setLanguage(const QString &code);
    // The card: the pointer is on it (it doesn't fade then), or it goes
    Q_INVOKABLE void keep(bool on);
    Q_INVOKABLE void dismiss();
    Q_INVOKABLE void openSettings();

    // Which listening model: the person's choice, else the best for this
    // computer (Turbo on 4 cores and 8 GB, Small otherwise), else one that's
    // here (Base works at once); "" when none is
    QString model() const;
    static QString bestModel();
    static bool modelPresent(const QString &id);

signals:
    void changed();
    void levelChanged();
    void wordsChanged();

private:
    void followPrefs();
    void sendKeyMonitor(bool force = false);
    void onIpcEvent(const QString &name, const QJsonObject &data);
    void setState(const QString &state, const QString &why = {});
    void readListener();
    void listenerGone(int code);
    void heardFinal(const QString &text);
    void showLive(const QString &live);
    void typeNow(const QString &round);
    void finished();
    void tidy();
    void placeCard();
    void cancel();
    bool refuseNow();
    void fadeLater();             // the card goes in 3 s, or 10 s with a button on it
    QString rulesWord(const char *source, const char *comment);
    bool sameBox() const;

    WayfireIpc *m_ipc = nullptr;
    QProcess *m_listener = nullptr;
    QByteArray m_pending;
    QString m_state = QStringLiteral("off");
    QString m_why;
    double m_level = 0;
    bool m_held = false;
    bool m_holdMode = false;
    bool m_tapsOn = false;
    bool m_escGrabbed = false;
    bool m_discard = false;       // what's still heard is thrown away (the focus went)
    bool m_restart = false;       // the language changed: listen again
    bool m_viaBox = true;         // the text box shows and takes the words (Fcitx)
    bool m_cardWords = false;
    bool m_terminal = false;
    bool m_kept = false;
    QString m_words;
    QString m_round;              // the round's text, as the rules made it
    QString m_typed;              // what of it is in the text box now
    QString m_lead;               // " " when the box got a space in front of the round
    bool m_spacedAsked = false;   // the round's first words were sent as "spaced"
    QString m_plain;              // Tidied: the plain version, for Undo
    QString m_live;
    QStringList m_requests;       // Tidied: shorter, polite, list
    QString m_mode;               // heard | commands | tidied, for this round
    QString m_target;
    QString m_program;            // Fcitx's name for the program typed into
    int m_window = -1;            // the window typed into
    QPoint m_at;
    QString m_tidyId;
    bool m_tidied = false;
    QTimer m_quiet;               // 8 s of quiet stops it
    QTimer m_fade;                // the card goes after it stopped (fadeLater)
    QTimer m_watch;               // the lock screen, while listening
    QHash<QString, std::shared_ptr<QTranslator>> m_rulesWords;   // the rules' words, per language
};
