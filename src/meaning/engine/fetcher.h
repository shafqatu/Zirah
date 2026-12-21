#pragma once
// SPDX-License-Identifier: GPL-3.0-or-later
// Fetches the model's files, one after another, as src/ai does the
// professor's: only files Zirah names itself (models.json, sealed: where
// from, how big, its SHA-256), into .NAME.part beside where they'll live; a
// download that stopped goes on from there (the part already here goes
// through the fingerprint again first); a file is only ever put in place once
// its size and its fingerprint are right, and a wrong one is deleted. Waits
// on a metered connection.
#include <QElapsedTimer>
#include <QFile>
#include <QList>
#include <QNetworkAccessManager>
#include <QObject>
#include <QPointer>
#include <QTimer>
#include <QUrl>

#include <functional>
#include <memory>

class QCryptographicHash;
class QNetworkReply;

namespace zirah::meaning
{
struct PinnedFile
{
    QString id, name;      // name: in the folder
    QUrl from;
    qint64 bytes = 0;
    QByteArray sha256;     // hex, small letters
};

class Fetcher : public QObject
{
    Q_OBJECT
  public:
    explicit Fetcher(const QString &folder, QObject *parent = nullptr);
    ~Fetcher() override;
    /** Seconds between looks at a connection that was metered or gone (tests: less) */
    void setPatience(int ms) { m_watch.setInterval(ms); }
    /** Says when not to use the connection */
    void setMetered(const std::function<bool()> &metered) { m_metered = metered; }

    bool have(const PinnedFile &f) const;
    /** Fetch these, in this order; what's already here is passed over */
    void want(const QList<PinnedFile> &files);
    /** Stop, and throw the parts away */
    void cancel();
    /** Stop, and keep the part for next time (the service going down) */
    void stop();

    bool busy() const { return !m_queue.isEmpty(); }
    QString current() const { return m_queue.isEmpty() ? QString() : m_queue.first().id; }
    /** "", "downloading", "waiting" (metered), "checking", "failed" */
    QString state() const { return m_state; }
    /** failed: space, size, wrong (the fingerprint), write, gone; waiting: offline or "" (metered) */
    QString why() const { return m_why; }
    qint64 needs() const { return m_needs; }   // with "space": the bytes missing
    qint64 done() const { return m_done; }
    qint64 perSecond() const { return m_rate; }

  signals:
    void changed();
    void arrived(const QString &id);
    void finished();      // the whole list is here

  private:
    void next();
    void read();
    void ended();
    void fail(const QString &why);
    void later();
    void drop(bool keepPart);
    QString partOf(const PinnedFile &f) const;
    QString placeOf(const PinnedFile &f) const;

    QString m_folder;
    std::function<bool()> m_metered;
    QNetworkAccessManager m_net;
    QPointer<QNetworkReply> m_reply;
    QList<PinnedFile> m_queue;
    QFile m_file;
    std::unique_ptr<QCryptographicHash> m_hash;
    QString m_state, m_why;
    qint64 m_done = 0, m_rate = 0, m_lastBytes = 0, m_needs = 0;
    bool m_answered = false;    // the server's answer to the range has been looked at
    QElapsedTimer m_clock;
    QTimer m_watch;             // metered now? not any more?
};
}
