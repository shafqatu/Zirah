#include "scanclient.h"

#include <QCoreApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QFileInfo>
#include <QJsonDocument>
#include <QTimer>

namespace Audio
{
namespace
{
constexpr int kMaxRestarts = 25;
}

ScanClient::ScanClient(Mode mode, QObject *parent) : QObject(parent), m_mode(mode) {}

ScanClient::~ScanClient() { cancel(); }

QString ScanClient::program()
{
    const QString env = qEnvironmentVariable("ZIRAH_AUDIO_SCAN");
    if (!env.isEmpty()) return env;
    const QString installed = QStringLiteral("/usr/libexec/zirah-audio-scan");
#if defined(ZIRAH_AUDIO_SCAN_DEV) && defined(ZIRAH_BUILD_DIR)
    // A program running from a build tree uses that tree's scanner. Only then:
    // an installed Zirah Audio never runs something from a build folder
    // (/var/tmp is anyone's to write in).
    const QString self = QCoreApplication::applicationFilePath();
    const QString tree = QStringLiteral(ZIRAH_BUILD_DIR) + u'/';
    if (!self.isEmpty() && self.startsWith(tree) && QFileInfo(QStringLiteral(ZIRAH_AUDIO_SCAN_DEV)).isExecutable())
        return QStringLiteral(ZIRAH_AUDIO_SCAN_DEV);
#endif
    return installed;
}

void ScanClient::start(const QStringList &roots, const QList<QStringList> &groups)
{
    cancel();
    m_roots = roots;
    m_groups.clear();
    m_total = 0;
    for (const QStringList &g : groups)
        if (!g.isEmpty()) {
            m_groups << g;
            m_total += int(g.size());
        }
    m_answered = m_restarts = m_done = 0;
    if (m_groups.isEmpty()) {
        QTimer::singleShot(0, this, &ScanClient::finished);
        return;
    }
    launch();
}

void ScanClient::cancel()
{
    if (!m_proc) return;
    QProcess *p = m_proc;
    m_proc = nullptr;
    p->disconnect(this);
    p->kill();
    p->waitForFinished(2000);
    p->deleteLater();
    m_groups.clear();
}

void ScanClient::launch()
{
    QStringList args;
    for (const QString &r : m_roots) args << QStringLiteral("--root") << r;
    if (m_mode == Loudness) args << QStringLiteral("--loudness");
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::ForwardedErrorChannel);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &ScanClient::readLines);
    connect(m_proc, &QProcess::finished, this, &ScanClient::exited);
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) exited();
    });
    m_proc->start(program(), args);
    // Everything at once: the scanner reads as it goes, and QProcess holds the rest
    QByteArray input;
    for (const QStringList &g : std::as_const(m_groups)) {
        for (const QString &p : g) input += p.toUtf8() + '\n';
        input += '\n';   // an album's end (a tags scan skips empty lines)
    }
    m_proc->write(input);
    m_proc->closeWriteChannel();
}

void ScanClient::readLines()
{
    if (!m_proc) return;
    // A line is a song's tags and two small covers; a reader that sends more
    // than this without ending a line has been taken over: stop it
    if (!m_proc->canReadLine() && m_proc->bytesAvailable() > (16 << 20)) {
        qWarning("zirah-audio-scan sent too much without a line end; stopped");
        m_proc->kill();
        return;
    }
    while (m_proc && m_proc->canReadLine()) {
        const QJsonObject line = QJsonDocument::fromJson(m_proc->readLine()).object();
        if (line.isEmpty() || m_groups.isEmpty()) continue;
        if (line.value("album").toBool()) {
            // Loudness: the album's line closes its group
            m_groups.removeFirst();
            m_answered = 0;
        } else {
            ++m_answered;
            ++m_done;
            emit progress(m_done, m_total);
            if (m_mode == Tags && m_answered >= m_groups.first().size()) {
                m_groups.removeFirst();
                m_answered = 0;
            }
        }
        emit result(line);
    }
}

void ScanClient::exited()
{
    if (!m_proc) return;
    readLines();
    QProcess *p = m_proc;
    m_proc = nullptr;
    p->deleteLater();
    if (!m_groups.isEmpty()) {
        // It stopped before answering everything: the file it was on is the one
        // that stopped it (or it couldn't start at all)
        const bool started = p->error() != QProcess::FailedToStart;
        QStringList &first = m_groups.first();
        if (m_answered < first.size()) {
            const QString culprit = first.at(m_answered);
            ++m_done;
            emit result(QJsonObject{{"path", culprit}, {"ok", false},
                                    {"error", started ? QStringLiteral("stopped the scanner") : QStringLiteral("the scanner didn't start")}});
            emit progress(m_done, m_total);
            if (m_mode == Tags) first = first.mid(m_answered + 1);
            else first.removeAt(m_answered);   // the album is measured again without it
        } else if (m_mode == Tags) {
            first.clear();
        }
        if (first.isEmpty()) m_groups.removeFirst();
        m_answered = 0;
        if (started && !m_groups.isEmpty() && ++m_restarts <= kMaxRestarts) {
            launch();
            return;
        }
        // Not starting, or stopping again and again: the rest are answered as unread
        for (const QStringList &g : std::as_const(m_groups))
            for (const QString &path : g) {
                ++m_done;
                emit result(QJsonObject{{"path", path}, {"ok", false}, {"error", QStringLiteral("not scanned")}});
            }
        m_groups.clear();
    }
    emit finished();
}

bool ScanClient::wait(int timeoutMs)
{
    if (!busy()) return true;
    QEventLoop loop;
    bool ended = false;
    auto c = connect(this, &ScanClient::finished, &loop, [&] { ended = true; loop.quit(); });
    QTimer::singleShot(timeoutMs, &loop, &QEventLoop::quit);
    loop.exec();
    disconnect(c);
    return ended;
}
}
