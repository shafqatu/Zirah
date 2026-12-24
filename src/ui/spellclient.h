#pragma once
// The apps' side of Zirah's spelling service (src/spell/service/server.h):
// one connection for the whole program, opened when a word is first asked
// about and closed after a minute of quiet (the service ends once nobody is
// connected, and gives its memory back). Words are asked about in batches and
// their answers kept; when the person adds a word, changes their languages or
// turns a field's spelling off anywhere, every program hears it and asks again.
//
// Without the service (a computer without it, tests) no word is ever wrong.
// $ZIRAH_SPELL_SOCKET names another socket (tests).
#include <QHash>
#include <QJsonObject>
#include <QLocalSocket>
#include <QObject>
#include <QSet>
#include <QStringList>
#include <QTimer>
#include <QVariantList>

#include <functional>

class SpellClient : public QObject
{
    Q_OBJECT

public:
    ~SpellClient() override;
    static SpellClient *instance();

    /** Control Panel's "Check spelling as I write". */
    bool on() const { return m_on; }
    /** The person's languages: [{code, name, state, pack}] (see the service). */
    QVariantList languages() const { return m_langs; }
    /** Fields where spelling is off: [{field, place}]. */
    QVariantList offFields() const { return m_off; }
    bool isOff(const QString &field) const;
    /** True once the service has answered (or there is none). */
    bool ready() const { return m_ready; }

    /** 1: right, 0: wrong, -1: not known yet (it's asked for; answered() follows). */
    int status(const QString &word);
    /** A word status() called right that no list of the person's judges (0.9.7):
     *  the language it looks like ("ru", "el"; one of theirs whose list is on
     *  its way), or "" (checked, or not known yet) */
    QString looksLike(const QString &word) const { return m_looks.value(word); }
    /** What it might have been. Asked now if it wasn't before: waits a moment at most. */
    QStringList suggestions(const QString &word, QStringList *checkedIn = nullptr);
    /** Asks for them without waiting (the first wrong words of a field). */
    void prefetch(const QString &word);

    void add(const QString &word, const QString &app);
    void setOff(const QString &field, const QString &place, bool off);
    /** Control Panel: Words I added, [{word, app, when}]. */
    void words(std::function<void(const QVariantList &)> done);
    void remove(const QString &word);
    /** What spelling languages would have: [{code, kind, pack}] (Control Panel's Add a language) */
    void kinds(const QStringList &codes, std::function<void(const QVariantList &)> done);
    /** Ask again (Control Panel's page opening). */
    void refresh();

signals:
    void answered();   // some words' answers came
    void changed();    // the languages, the switch, the fields or the words changed: ask again

private:
    explicit SpellClient(QObject *parent = nullptr);
    bool connected();
    void send(QJsonObject question, std::function<void(const QJsonObject &)> answer = {});
    void onReadyRead();
    void askQueued();
    void forget();

    QLocalSocket m_socket;
    QByteArray m_buffer;
    int m_next = 1;
    QHash<int, std::function<void(const QJsonObject &)>> m_waiting;
    QHash<QString, bool> m_known;
    QHash<QString, QString> m_looks;   // words no list of theirs judges: the language they look like ("ru")
    QSet<QString> m_asked;
    QStringList m_queue;
    struct Suggested { QStringList words, in; };
    QHash<QString, Suggested> m_suggested;
    QSet<QString> m_suggesting;
    QTimer m_batch, m_quiet, m_retry;
    bool m_on = true, m_ready = false, m_unavailable = false;
    QVariantList m_langs, m_off;
};
