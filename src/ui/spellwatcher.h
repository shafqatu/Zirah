#pragma once
// The wavy lines under misspelt words in one writing field (a TextEdit or a
// TextInput). It sits inside the field (SpellCheck.qml puts it there), so its
// place is the text's own, also in a window turned round for Urdu (the field's
// text isn't mirrored, and neither are the field's other children).
//
// It finds the words, asks the spelling service (SpellClient) about them, and
// draws a wave under each one it doesn't know. Not checked: what isn't a
// word (numbers, addresses, paths, code), passwords, fields that can't be
// written in, and the word the person is still writing.
// Keys in the field: F7 (the next marked word), Shift+F10 and the Menu key
// (the menu, as a right-click); while the F7 card is open Enter, Escape, the
// arrows and F7 go to it, and the field keeps its selection.
#include <QColor>
#include <QPointer>
#include <QQuickItem>
#include <QSet>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class SpellClient;

class SpellWatcher : public QQuickItem
{
    Q_OBJECT
    QML_ELEMENT
    // The field (default: the item it's in)
    Q_PROPERTY(QQuickItem *target READ target WRITE setTarget NOTIFY targetChanged)
    // Where it is, for "Don't check spelling here": "mail/body", and in words, "Mail's message text"
    Q_PROPERTY(QString field READ field WRITE setField NOTIFY fieldChanged)
    Q_PROPERTY(QString place READ place WRITE setPlace NOTIFY fieldChanged)
    // The app's name, for "Words I added" (Added in)
    Q_PROPERTY(QString app READ app WRITE setApp NOTIFY fieldChanged)
    // False: not checked now (a code block, a field showing a password)
    Q_PROPERTY(bool active READ active WRITE setActive NOTIFY stateChanged)
    Q_PROPERTY(QColor color READ color WRITE setColor NOTIFY colorChanged)
    // While the F7 card is open its keys come to it (cardKey)
    Q_PROPERTY(bool cardOpen READ cardOpen WRITE setCardOpen NOTIFY cardOpenChanged)
    // Lines that start with ">" (an answered mail's words) aren't checked
    Q_PROPERTY(bool skipQuotes READ skipQuotes WRITE setSkipQuotes NOTIFY stateChanged)
    // Shift+F10 and the Menu key open the field's menu (false: the app's own menu has them)
    Q_PROPERTY(bool menuKeys READ menuKeys WRITE setMenuKeys NOTIFY menuKeysChanged)
    Q_PROPERTY(int count READ count NOTIFY marksChanged)
    // Checked here now: the switch is on, the field's spelling isn't off, it can be written in
    Q_PROPERTY(bool checking READ checking NOTIFY stateChanged)
    // Control Panel's "Check spelling as I write"
    Q_PROPERTY(bool on READ on NOTIFY stateChanged)
    // "Don't check spelling here" was chosen for this field (anywhere)
    Q_PROPERTY(bool switchedOff READ switchedOff NOTIFY stateChanged)
    // The person's languages: [{code, name, state, pack}]
    Q_PROPERTY(QVariantList languages READ languages NOTIFY stateChanged)
    // Words here no list of the person's judges (0.9.7, board SpellingPacks):
    // {count: all of them, lang: the language most of those in the commonest
    // letters look like ("ru"), of: how many are in those letters}, or {}
    Q_PROPERTY(QVariantMap unchecked READ unchecked NOTIFY marksChanged)

public:
    explicit SpellWatcher(QQuickItem *parent = nullptr);

    QQuickItem *target() const { return m_target; }
    void setTarget(QQuickItem *t);
    QString field() const { return m_field; }
    void setField(const QString &f);
    QString place() const { return m_place; }
    void setPlace(const QString &p);
    QString app() const { return m_app; }
    void setApp(const QString &a);
    bool active() const { return m_active; }
    void setActive(bool a);
    QColor color() const { return m_color; }
    void setColor(const QColor &c);
    bool cardOpen() const { return m_cardOpen; }
    void setCardOpen(bool o);
    bool skipQuotes() const { return m_skipQuotes; }
    void setSkipQuotes(bool q);
    bool menuKeys() const { return m_menuKeys; }
    void setMenuKeys(bool m);
    int count() const { return int(m_bad.size()); }
    bool checking() const;
    bool on() const;
    bool switchedOff() const;
    QVariantList languages() const;
    QVariantMap unchecked() const;

    /** The marked word at a place in the text: {start, end, word}, or {} */
    Q_INVOKABLE QVariantMap markAt(int position) const;
    /** The word no list judges at a place in the text: {start, end, word, lang}, or {} */
    Q_INVOKABLE QVariantMap uncheckedAt(int position) const;
    /** The next marked word from a place (round to the start again): {start, end, word, index, total}, or {} */
    Q_INVOKABLE QVariantMap next(int from) const;
    /** Where a piece of the text is, in this item */
    Q_INVOKABLE QRectF rectOf(int start, int end) const;
    /** Where the text from START to END is, one rectangle a line (read aloud's tint) */
    Q_INVOKABLE QVariantList rectsOf(int start, int end) const;
    Q_INVOKABLE QStringList suggestions(const QString &word);
    /** The languages it was looked for in, by name ("English (US)", "Deutsch") */
    Q_INVOKABLE QStringList checkedIn(const QString &word);
    Q_INVOKABLE void replace(int start, int end, const QString &with);
    /** Every place the word is marked in this field. Returns how many. */
    Q_INVOKABLE int replaceAll(const QString &word, const QString &with);
    Q_INVOKABLE void addWord(const QString &word);
    /** Not marked in this field again (until it's made again) */
    Q_INVOKABLE void ignore(const QString &word);
    Q_INVOKABLE void turnOff();
    Q_INVOKABLE void turnOn();
    /** Check again now (a field given new text by its app) */
    Q_INVOKABLE void recheck();
    /** Control Panel › Language & Region, at its Spelling card (through zirah-open, which walled apps may run) */
    Q_INVOKABLE void openSettings();
    /** Control Panel's Add a language, showing the ones Zirah can check, with
     *  this one picked ("ru"; "" none), through zirah-open add-spelling */
    Q_INVOKABLE void addLanguage(const QString &lang);

signals:
    void targetChanged();
    void fieldChanged();
    void stateChanged();
    void colorChanged();
    void cardOpenChanged();
    void menuKeysChanged();
    void marksChanged();
    void menuWanted(qreal x, qreal y, bool fromKeyboard);   // Shift+F10, the Menu key (in this item)
    void nextWanted();                                       // F7
    void cardKey(int key);                                   // a key for the open F7 card

protected:
    bool eventFilter(QObject *watched, QEvent *event) override;
    QSGNode *updatePaintNode(QSGNode *old, UpdatePaintNodeData *) override;
    void itemChange(ItemChange change, const ItemChangeData &value) override;

private slots:
    void onTextChanged();
    void onCursorMoved();
    void onLayoutChanged();
    void onFocusChanged();
    void onStateChanged();

private:
    struct Word { int start, end; QString text; };
    QList<Word> words(const QString &text) const;
    void hook();
    void scan();
    void layoutWaves();
    QString text() const;
    int cursor() const;
    bool writable() const;

    QPointer<QQuickItem> m_target;
    bool m_ownTarget = true;
    QString m_field, m_place, m_app;
    bool m_active = true, m_cardOpen = false, m_menuKeys = true, m_skipQuotes = false;
    QColor m_color = QColor(0xDC, 0x26, 0x26);
    QList<Word> m_bad;              // the marked words, in order
    struct Unchecked { Word word; QString lang; };
    QList<Unchecked> m_unchecked;   // words no list judges, and what they look like
    QList<QRectF> m_waves;          // where their waves go
    QSet<QString> m_ignored;
    // The word being written: not marked until the cursor leaves it (a move
    // that didn't change the text: a click, an arrow) or the field is left
    bool m_writing = false;
    int m_lengthAtMove = -1;
    QTimer m_scanSoon, m_placeSoon;
    bool m_newTexture = true;
};
