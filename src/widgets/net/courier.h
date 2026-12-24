#pragma once
// zirah-widget-net once it is walled (src/widgets/CONTRACT.md, "The
// courier"): the requests of one widget, which has no network of its own,
// with the person's key added for its own site only, and the replies
// without it. The host gives it the keys on stdin; it tells the host on
// stdout when a key was used, is missing or was refused.
#include "framelink.h"
#include "rules.h"

#include <QElapsedTimer>
#include <QHash>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>

class QNetworkReply;
class QSocketNotifier;

namespace zirah::widgetnet
{
class Courier : public QObject
{
    Q_OBJECT
public:
    // `online`: the agreed hosts; `keyHosts`: those with a key (requests to
    // them wait for the host's "keys" line); `fd`: the socket to the widget
    // (or a preview); perMinuteWithKey / perMinute: how many requests a minute
    Courier(const QStringList &online, const QStringList &keyHosts, int fd, int perMinuteWithKey, int perMinute, QObject *parent = nullptr);
    void start();

private:
    struct Key
    {
        KeySpec spec;
        QByteArray key;              // "" while the person hasn't given one
        QList<QByteArray> forms;     // the ways it may come back
    };
    struct Job
    {
        quint64 id = 0;
        QByteArray method, body;
        QUrl url;                    // where it goes now (the widget's address, or a redirect's)
        QList<Header> headers;       // the widget's, already cleaned of Zirah's
        int hops = 0;
        bool withKey = false;        // the request now going has the key
        QString keyHost;             // the site whose key it carries
        QString keyedHost;           // the site a key went to, on any hop: no redirect away from it
        qint64 startedAt = -1;
        QPointer<QNetworkReply> reply;
        QByteArray data;
        qint64 queuedAt = 0;
    };

    void fromHost();
    void hostLine(const QByteArray &line);
    void request(const QJsonObject &head, const QByteArray &body);
    void pump();
    void go(Job &job);
    void finished(quint64 id);
    void answer(quint64 id, int status, const QString &reason, const QList<Header> &headers, const QByteArray &body, const QString &error = {});
    void fail(quint64 id, const QString &error);
    void tellHost(const QJsonObject &line);
    bool allowNow(bool withKey);
    const Key *keyFor(const QString &host) const;
    QList<QByteArray> allForms() const;      // the keys' of now and every one before (m_retired)
    const Masker &notOf(const QString &host); // every form but `host`'s own (of now and before), for redirects

    QStringList m_online, m_keyHosts;
    Link *m_link = nullptr;
    QNetworkAccessManager m_nam;
    QSocketNotifier *m_stdin = nullptr;
    QByteArray m_stdinBuffer;
    QHash<QString, Key> m_keys;      // host → its key
    // The forms of keys changed or removed while this courier runs: masked
    // still, in a reply on its way and in any later one (a site may send back
    // a key it was given before)
    // (by site, oldest first; at most kRetiredMax bytes in all)
    QList<QPair<QString, QByteArray>> m_retired;
    Masker m_masker;                 // allForms(), made at each "keys" line
    QHash<QString, Masker> m_notOf;  // notOf()'s, made when first needed after a "keys" line
    bool m_keysKnown = false;        // the host's first "keys" line came
    QHash<quint64, Job> m_jobs;
    QList<quint64> m_waiting;        // not started yet: for the keys, or for a free place
    int m_running = 0;
    QList<qint64> m_sent, m_sentWithKey;   // when, in the last minute
    int m_perMinuteWithKey, m_perMinute;
    QElapsedTimer m_clock;
    QTimer m_tick;                   // what waits too long is answered
};
}
