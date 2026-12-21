#pragma once
// Clipboard history, Super+V (canvas board TypingClipboardEmoji; docs/design.md
// "Clipboard history"). Off until the first Super+V asks (pref clip.history:
// "ask", "on", "off"); then the last 25 copies, in memory, gone when you log
// out (clip.forget: "hour", "logout", "never"); pins stay, kept in the login
// keyring (Zirah's Secret Service), so they're locked with the login
// password.
//
// Never kept:
//   - copies marked secret (Zirah Passwords and the keyring:
//     x-kde-passwordManagerHint, as KeePassXC does): a line says one came;
//   - copies that look secret (clip.secretCheck, on at first): card numbers
//     (Luhn), private keys, API tokens (GitHub, Slack, AWS, Google, OpenAI
//     style, JSON web tokens), one-time codes: checked here, then dropped;
//   - copies made in apps the person named (clip.exclude) and in Passwords;
//   - anything while the screen is locked.
// The copies come from ClipboardWatch (clipwatch.h); pasting one types it in
// through Fcitx (typing.h) or puts it back on the clipboard and presses
// Ctrl+V for you.
#include <QDateTime>
#include <QHash>
#include <QImage>
#include <QObject>
#include <QQuickImageProvider>
#include <QTimer>
#include <QVariantList>
#include <QtQml/qqmlregistration.h>

class QJSEngine;
class QQmlEngine;

class ClipboardHistory : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Clipboard)
    QML_SINGLETON
    // "ask" (never asked yet), "on", "off"
    Q_PROPERTY(QString state READ state NOTIFY changed)
    // Newest first, pins first: [{id, kind (text, link, colour, picture,
    // files, secret), text, detail, app, time, pinned, why}]
    Q_PROPERTY(QVariantList items READ items NOTIFY changed)
    Q_PROPERTY(int pinnedCount READ pinnedCount NOTIFY changed)
    // The panel is open (ClipboardPanel.qml)
    Q_PROPERTY(bool open READ isOpen NOTIFY openChanged)
    // When copies were made today, for Keyboard & Mouse › Typing's timeline
    // (minutes since midnight), and when each was forgotten
    Q_PROPERTY(QVariantList today READ today NOTIFY changed)

public:
    explicit ClipboardHistory(QObject *parent = nullptr);
    static ClipboardHistory *instance();
    static ClipboardHistory *create(QQmlEngine *, QJSEngine *);

    QString state() const;
    QVariantList items() const;
    int pinnedCount() const;
    bool isOpen() const { return m_open; }
    QVariantList today() const;
    QImage picture(const QString &id) const;
    /** A copy made on the Mac (Zirah for Mac, maclink.h): kept like any copy, from "Your Mac" */
    void addFromMac(const QHash<QString, QByteArray> &data);

    /** Super+V: the panel, or (off) paste the last copy as Ctrl+V would */
    Q_INVOKABLE void toggle();
    Q_INVOKABLE void close();
    /** The first Super+V's question: keep a history from now on, or not */
    Q_INVOKABLE void answer(bool on);
    /** Paste a copy where the cursor is; plain: its text only */
    Q_INVOKABLE void paste(const QString &id, bool plain = false);
    Q_INVOKABLE void pin(const QString &id, bool on);
    Q_INVOKABLE void remove(const QString &id);
    /** Everything but the pins */
    Q_INVOKABLE void clear();
    Q_INVOKABLE void clearPins();
    /** Unpacked after a trip (src/travel): the pins the login keyring has again */
    void readPins();

signals:
    void changed();
    void openChanged();

private:
    struct Item {
        QString id;
        QString kind;                       // text, link, colour, picture, files, secret
        QString text;                       // text, link, colour, file list ("" for pictures and secrets)
        QHash<QString, QByteArray> data;    // the copy as it came (for pasting back)
        QImage picture;                     // a small copy of a picture, for the panel (pasting uses data)
        QSize size;                         // the picture's own size
        QString app, appId, why;
        QDateTime time;
        bool pinned = false;
    };
    void onCopied(const QHash<QString, QByteArray> &data, bool secret);
    void add(Item item);
    void forgetOld();
    void loadPins();
    void savePins();
    QVariantMap toMap(const Item &item) const;
    QString pref(const char *key, const QString &fallback) const;

    QList<Item> m_items;
    QString m_pictureState;                 // pictures of the shell: "ask" or "on"
    QList<QPair<int, bool>> m_today;        // minute of the day, forgotten
    bool m_open = false;
    bool m_pinsLoaded = false;
    bool m_fromMac = false;
    QTimer m_hourly;
    int m_next = 1;
};

// image://clipboard/<id>: a picture copy, for the panel
class ClipboardImages : public QQuickImageProvider
{
public:
    ClipboardImages() : QQuickImageProvider(QQuickImageProvider::Image) {}
    QImage requestImage(const QString &id, QSize *size, const QSize &requested) override;
};
