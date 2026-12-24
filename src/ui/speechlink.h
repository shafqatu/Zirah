#pragma once
// Voice typing and read aloud from a Zirah app's text (SpellCheck.qml's
// "Start voice typing" and "Read aloud"; the shell's voicetyping.h and
// readaloud.h). Read aloud hands the text to the shell over D-Bus
// (org.zirah.Shell.ReadAloud) and hears back the sentence and word being
// said, for the field to tint and mark. Apps walled off from D-Bus (Mail,
// Office, PDF…) can't: they ask zirah-open, and the shell reads what's
// selected, without following along. Voice typing always goes through
// zirah-open (zirah-open voice-typing): the words come to the field from the
// input method, like typed ones.
#include <QObject>
#include <QtQml/qqmlregistration.h>

class SpeechLink : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    // Reading this field's text (the shell said where it got to)
    Q_PROPERTY(bool reading READ reading NOTIFY readingChanged)

  public:
    explicit SpeechLink(QObject *parent = nullptr);
    ~SpeechLink() override;
    bool reading() const { return m_id != 0; }

    /** Reads TEXT aloud from the sentence at FROM; false when the shell can't be
     *  asked over D-Bus (then readSelection() is what's left) */
    Q_INVOKABLE bool read(const QString &text, int from);
    Q_INVOKABLE void stop();
    /** The selection, through zirah-open read-aloud (no following along) */
    Q_INVOKABLE void readSelection();
    Q_INVOKABLE void startVoiceTyping();

  signals:
    void readingChanged();
    /** The sentence (START, END) and its word (-1 until known), in the text's places */
    void reached(int start, int end, int wordStart, int wordEnd);
    void ended();
    // Super+R: the shell asks the text box with the keyboard to read
    void wanted();

  private slots:
    void onReached(uint id, int start, int end, int wordStart, int wordEnd);
    void onEnded(uint id);
    void onWanted();

  private:
    void listen(bool on);
    uint m_id = 0;
    bool m_listening = false;
};
