#pragma once
// Look up anywhere (Zirah Dictionary, design C, 10 Dec 2026): Super+Shift+D
// (zirah-shell --look-up, the shell's LookUp on D-Bus) shows a card at the
// top of the screen with the selected word's first meanings, how it's said
// and similar words, from zirah-dictionary-lookup: the dictionaries on this
// computer only, never online. "Open in Dictionary" opens the word there.
//
// The selected text (Wayland's primary selection) is read once the card has
// the keyboard, as Ask Professor does; with nothing selected, what was copied.
// A copy marked secret (Zirah Passwords, the keyring, KeePassXC) is never
// read. The card keeps nothing.
#include <QObject>
#include <QProcess>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class LookUpCard : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(LookUp)
    QML_SINGLETON
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    // The word asked about (from the selection, or typed in the card)
    Q_PROPERTY(QString word READ word NOTIFY changed)
    // "" (waiting for the keyboard), reading, nothing (no word selected),
    // done (card), missing (Dictionary isn't installed)
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // zirah-dictionary-lookup --card: {found, word, syllables, ipa, senses: [{pos, text, example}],
    // total, similar, suggestions, speech}
    Q_PROPERTY(QVariantMap card READ card NOTIFY changed)
    Q_PROPERTY(bool saying READ saying NOTIFY sayingChanged)

  public:
    // (no default: QML would make a default-constructible singleton itself, not through create())
    explicit LookUpCard(QObject *parent);
    static LookUpCard *instance();
    /** The card if it has been made (Super+Shift+D), else null; never makes it */
    static LookUpCard *existing();
    static LookUpCard *create(QQmlEngine *, QJSEngine *);

    bool isOpen() const { return m_open; }
    QString word() const { return m_word; }
    QString state() const { return m_state; }
    QVariantMap card() const { return m_card; }
    bool saying() const { return m_say.state() != QProcess::NotRunning; }

    /** Show the card: for this word, or ("") for the selection */
    void show(const QString &word);
    Q_INVOKABLE void close();
    /** The card has the keyboard: read the selection (or the copy) */
    Q_INVOKABLE void takeSelection();
    Q_INVOKABLE void lookUp(const QString &word);
    Q_INVOKABLE void say();
    Q_INVOKABLE void copy(const QString &text);
    /** A selection, cut to the word or few words it's about ("" if none) */
    static QString wordIn(const QString &text);

  signals:
    void openChanged();
    void changed();
    void sayingChanged();

  private:
    static QString program();
    // Stops a lookup still running; its finished() is then ignored (it has no answer)
    void stopReading();
    bool m_open = false;
    bool m_stopping = false;
    bool m_wantSelection = false;
    QString m_word, m_state;
    QVariantMap m_card;
    QProcess m_proc, m_say;
};
