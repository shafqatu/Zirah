#include "picturehelper.h"

#include <QCoreApplication>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

#include <cstring>

namespace
{
constexpr int kMaxSide = 4096;

QString helperProgram()
{
    // A build folder's copy beside the app (tests); otherwise the installed one
    const QString local = QCoreApplication::applicationDirPath() + QStringLiteral("/zirah-notes-pictures");
    if (!QCoreApplication::applicationDirPath().startsWith(QLatin1String("/usr/")) && QFileInfo(local).isExecutable()) return local;
    return QStringLiteral("/usr/libexec/zirah-notes-pictures");
}
}

PictureHelper::PictureHelper(bool web, QObject *parent) : QObject(parent), m_web(web) {}

PictureHelper::~PictureHelper()
{
    if (m_proc) {
        m_proc->disconnect(this);
        m_proc->closeWriteChannel();
        if (!m_proc->waitForFinished(300)) m_proc->kill();
    }
}

bool PictureHelper::ensureStarted()
{
    if (m_proc && m_proc->state() != QProcess::NotRunning) return true;
    if (m_starts >= 4) return false;      // it keeps failing: pictures stay as placeholders
    ++m_starts;
    delete m_proc;
    m_proc = new QProcess(this);
    m_proc->setProcessChannelMode(QProcess::SeparateChannels);
    m_proc->setStandardErrorFile(QProcess::nullDevice());
    connect(m_proc, &QProcess::readyReadStandardOutput, this, &PictureHelper::readOutput);
    connect(m_proc, &QProcess::finished, this, &PictureHelper::stopped);
    connect(m_proc, &QProcess::errorOccurred, this, [this](QProcess::ProcessError e) {
        if (e == QProcess::FailedToStart) stopped();
    });
    m_buffer.clear();
    m_need = -1;
    m_headerId = -1;
    m_proc->start(helperProgram(), m_web ? QStringList{QStringLiteral("--web")} : QStringList{});
    return true;
}

void PictureHelper::requestBytes(int id, const QByteArray &bytes)
{
    if (m_web || !ensureStarted()) { emit done(id, {}, QStringLiteral("failed")); return; }
    m_inFlight << id;
    QByteArray line = QJsonDocument(QJsonObject{{"id", id}, {"bytes", bytes.size()}}).toJson(QJsonDocument::Compact);
    line += '\n';
    m_proc->write(line);
    m_proc->write(bytes);
}

void PictureHelper::requestUrl(int id, const QUrl &url)
{
    if (!m_web || !ensureStarted()) { emit done(id, {}, QStringLiteral("failed")); return; }
    m_inFlight << id;
    QByteArray line = QJsonDocument(QJsonObject{{"id", id}, {"url", url.toString(QUrl::FullyEncoded)}}).toJson(QJsonDocument::Compact);
    line += '\n';
    m_proc->write(line);
}

void PictureHelper::readOutput()
{
    m_buffer += m_proc->readAllStandardOutput();
    for (;;) {
        if (m_need >= 0) {
            if (m_buffer.size() < m_need) return;
            QImage image(m_w, m_h, QImage::Format_ARGB32_Premultiplied);
            if (!image.isNull()) {
                for (int y = 0; y < m_h; ++y)
                    std::memcpy(image.scanLine(y), m_buffer.constData() + qsizetype(y) * m_w * 4, size_t(m_w) * 4);
                image.setDevicePixelRatio(m_dpr);
            }
            m_buffer.remove(0, m_need);
            m_need = -1;
            m_inFlight.removeOne(m_headerId);
            emit done(m_headerId, image, image.isNull() ? QStringLiteral("failed") : QString());
            continue;
        }
        const qsizetype nl = m_buffer.indexOf('\n');
        if (nl < 0) {
            if (m_buffer.size() > 64 * 1024) m_proc->kill();   // not the helper's answers
            return;
        }
        const QJsonObject o = QJsonDocument::fromJson(m_buffer.left(nl)).object();
        m_buffer.remove(0, nl + 1);
        const int id = o.value("id").toInt(-1);
        if (!m_inFlight.contains(id)) continue;
        if (!o.value("ok").toBool()) {
            m_inFlight.removeOne(id);
            emit done(id, {}, o.value("error").toString(QStringLiteral("failed")));
            continue;
        }
        // Plain pixels only, of a sensible size: Notes decodes nothing from the helper
        const int w = o.value("w").toInt(), h = o.value("h").toInt();
        const qint64 bytes = o.value("bytes").toInteger(-1);
        if (w <= 0 || h <= 0 || w > kMaxSide || h > kMaxSide || bytes != qint64(w) * h * 4) {
            m_proc->kill();
            return;
        }
        m_headerId = id;
        m_w = w;
        m_h = h;
        m_dpr = qBound(1.0, o.value("dpr").toDouble(1), 8.0);
        m_need = bytes;
    }
}

void PictureHelper::stopped()
{
    const QList<int> lost = m_inFlight;
    m_inFlight.clear();
    m_buffer.clear();
    m_need = -1;
    for (int id : lost) emit done(id, {}, QStringLiteral("failed"));
}
