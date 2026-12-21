#include "webapps.h"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>

namespace
{
constexpr const char *kSite = "/usr/bin/zirah-site";
}

WebAppsStatus::WebAppsStatus(QObject *parent)
    : QObject(parent)
{
    refresh();
}

void WebAppsStatus::refresh()
{
    QProcess p;
    p.start(QString::fromLatin1(kSite), {QStringLiteral("list")});
    if (!p.waitForFinished(10000)) {
        p.kill();
        return;
    }
    const QJsonObject o = QJsonDocument::fromJson(p.readAllStandardOutput().trimmed()).object();
    m_apps = o.value(QLatin1String("apps")).toArray().toVariantList();
    m_video = o.value(QLatin1String("video")).toObject().toVariantMap();
    emit changed();
}

void WebAppsStatus::checkVideo()
{
    if (m_proc) return;
    auto *p = new QProcess(this);
    connect(p, &QProcess::finished, this, [this, p] {
        p->deleteLater();
        refresh();
    });
    p->start(QString::fromLatin1(kSite), {QStringLiteral("video"), QStringLiteral("--check")});
}

void WebAppsStatus::turnOn(const QString &id)
{
    runSite(id, {QStringLiteral("enable"), id});
}

void WebAppsStatus::turnOff(const QString &id, bool signOut)
{
    QStringList args{QStringLiteral("disable"), id};
    if (signOut) args << QStringLiteral("--sign-out");
    runSite(id, args);
}

void WebAppsStatus::open(const QString &id)
{
    QProcess::startDetached(QString::fromLatin1(kSite), {QStringLiteral("run"), id});
}

void WebAppsStatus::runSite(const QString &id, const QStringList &args)
{
    if (m_proc) return;   // one at a time
    m_busyId = id;
    m_progress = -1;
    m_progressText = args.first() == QLatin1String("enable") ? tr("Adding…") : tr("Removing…");
    m_error.clear();
    m_errorId.clear();
    m_out.clear();
    emit changed();
    m_proc = new QProcess(this);
    connect(m_proc, &QProcess::readyReadStandardOutput, this, [this] {
        m_out += m_proc->readAllStandardOutput();
        qsizetype nl;
        while ((nl = m_out.indexOf('\n')) >= 0) {
            const QByteArray l = m_out.left(nl);
            m_out.remove(0, nl + 1);
            line(l);
        }
    });
    connect(m_proc, &QProcess::finished, this, [this](int code) {
        if (code != 0 && m_error.isEmpty()) {
            m_error = tr("Something went wrong");
            m_errorId = m_busyId;
        }
        m_proc->deleteLater();
        m_proc = nullptr;
        m_busyId.clear();
        m_progress = -1;
        refresh();
    });
    m_proc->start(QString::fromLatin1(kSite), args);
}

void WebAppsStatus::line(const QByteArray &json)
{
    const QJsonObject o = QJsonDocument::fromJson(json).object();
    const QString step = o.value(QLatin1String("step")).toString();
    if (step == QLatin1String("video")) {
        const double done = o.value(QLatin1String("done")).toDouble(), total = o.value(QLatin1String("total")).toDouble();
        m_progress = total > 0 ? done / total : -1;
        m_progressText = tr("Getting it ready… %1 of %2 MB").arg(qRound(done / 1048576.0)).arg(qRound(total / 1048576.0));
    } else if (step == QLatin1String("video-check")) {
        m_progressText = tr("Getting the video add-on…");
    } else if (step == QLatin1String("icon")) {
        m_progressText = tr("Getting its icon…");
    } else if (o.contains(QLatin1String("ok")) && !o.value(QLatin1String("ok")).toBool()) {
        const QString e = o.value(QLatin1String("error")).toString();
        m_error = e == QLatin1String("not-available") ? tr("Not on this computer yet") : e;
        m_errorId = m_busyId;
    }
    emit changed();
}
