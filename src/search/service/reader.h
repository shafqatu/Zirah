#pragma once
// The search service's side of the sealed reader (zirah-search-read): one
// reader process, one file at a time, a time limit for each, started again
// after a crash or a few hundred files (whatever a file did to it stays in
// that process).
#include <QJsonObject>
#include <QObject>
#include <QProcess>
#include <QTimer>

class ReaderClient : public QObject
{
    Q_OBJECT
  public:
    explicit ReaderClient(QObject *parent = nullptr);
    ~ReaderClient() override;
    bool busy() const { return m_id != 0; }
    /** Ask for one file (KIND, FLAGS as in extract.h); done() follows, always */
    void read(qint64 id, const QString &path, const QString &kind, const QString &flags);
    /** Stop reading now; the file being read stays waiting (no done()) */
    void stop();
    qint64 pid() const { return m_proc ? m_proc->processId() : 0; }
    static QString program();

  signals:
    void done(qint64 id, const QJsonObject &result);

  private:
    bool ensure();
    void kill();
    void finish(const QJsonObject &result);
    QProcess *m_proc = nullptr;
    QByteArray m_buffer;
    qint64 m_id = 0;
    int m_served = 0;
    QTimer m_timeout;
};
