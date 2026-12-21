#include "reader.h"

#include <QCoreApplication>
#include <QDir>
#include <QFile>
#include <QJsonDocument>

namespace
{
constexpr int kFilesPerReader = 400;
constexpr int kSecondsPerFile = 25;
}

ReaderClient::ReaderClient(QObject *parent) : QObject(parent)
{
    m_timeout.setSingleShot(true);
    m_timeout.setInterval(kSecondsPerFile * 1000);
    connect(&m_timeout, &QTimer::timeout, this, [this] {
        // Too slow (a file made to hang a reader, or a huge one): names only
        kill();
        finish({{"ok", false}, {"error", "took too long"}});
    });
}

ReaderClient::~ReaderClient() { stop(); }

QString ReaderClient::program()
{
    // A service run from the build tree uses the reader built next to it
    const QByteArray dev = qgetenv("ZIRAH_SEARCH_READ_DEV");
    if (!dev.isEmpty()) return QFile::decodeName(dev);
#ifdef ZIRAH_SEARCH_READ_DEV
    if (!QCoreApplication::applicationFilePath().startsWith(QLatin1String("/usr/"))) return QStringLiteral(ZIRAH_SEARCH_READ_DEV);
#endif
    return QStringLiteral("/usr/libexec/zirah-search-read");
}

bool ReaderClient::ensure()
{
    if (m_proc && m_proc->state() == QProcess::Running && m_served < kFilesPerReader) return true;
    kill();
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
    m_proc->setStandardErrorFile(QProcess::nullDevice());
    // Nothing from the session it doesn't need
    QProcessEnvironment env;
    env.insert(QStringLiteral("HOME"), QDir::homePath());
    env.insert(QStringLiteral("LANG"), QStringLiteral("C.UTF-8"));
    env.insert(QStringLiteral("PATH"), QStringLiteral("/usr/bin:/bin"));
    m_proc->setProcessEnvironment(env);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this, p = m_proc] {
        if (p != m_proc) return;
        m_buffer += p->readAllStandardOutput();
        const qsizetype nl = m_buffer.indexOf('\n');
        if (nl < 0) return;
        const QByteArray line = m_buffer.left(nl);
        m_buffer.remove(0, nl + 1);
        finish(QJsonDocument::fromJson(line).object());
    });
    connect(m_proc, &QProcess::finished, this, [this, p = m_proc] {
        if (p != m_proc) return;
        // Crashed or walled off while reading: that file gets names only
        if (m_id) finish({{"ok", false}, {"error", "the reader stopped"}});
    });
    m_proc->start(program(), {QStringLiteral("--root"), QDir::homePath(), QStringLiteral("--data-mb"), QStringLiteral("1024")});
    m_served = 0;
    m_buffer.clear();
    if (!m_proc->waitForStarted(5000)) {
        qWarning("zirah-search: can't start %s", qPrintable(program()));
        kill();
        return false;
    }
    return true;
}

void ReaderClient::read(qint64 id, const QString &path, const QString &kind, const QString &flags)
{
    m_id = id;
    if (!ensure()) {
        finish({{"ok", false}, {"error", "no reader"}});
        return;
    }
    ++m_served;
    m_timeout.start();
    m_proc->write(kind.toLatin1() + '\t' + flags.toLatin1() + '\t' + QFile::encodeName(path) + '\n');
}

void ReaderClient::finish(const QJsonObject &result)
{
    m_timeout.stop();
    const qint64 id = m_id;
    m_id = 0;
    if (id) emit done(id, result.isEmpty() ? QJsonObject{{"ok", false}, {"error", "no answer"}} : result);
}

void ReaderClient::stop()
{
    // Paused, turned off or rebuilt: the file being read is simply read again
    // later (it stays waiting in the index), not marked as unreadable
    m_timeout.stop();
    m_id = 0;
    kill();
}

void ReaderClient::kill()
{
    if (!m_proc) return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    p->disconnect(this);
    p->kill();
    p->waitForFinished(1000);
    p->deleteLater();
}
