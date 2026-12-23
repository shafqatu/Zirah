// SPDX-License-Identifier: GPL-3.0-or-later
#include "shopfirmware.h"
#include "fwupdbus.h"
#include "shop.h"

#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDBusConnectionInterface>
#include <QDBusPendingCallWatcher>
#include <QDBusUnixFileDescriptor>
#include <QFile>
#include <QFileInfo>
#include <QFutureWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QNetworkReply>
#include <QProcess>
#include <QRegularExpression>
#include <QtConcurrent>

#include <fcntl.h>
#include <sys/mman.h>
#include <unistd.h>

static ShopFirmware *g_firmware = nullptr;

namespace
{
constexpr qint64 kMostCab = 512LL * 1024 * 1024;

// The file in memory, sealed so it can't change after the checksum was checked
int sealedCopy(const QByteArray &cab)
{
    const int fd = memfd_create("firmware.cab", MFD_CLOEXEC | MFD_ALLOW_SEALING);
    if (fd < 0) return -1;
    qint64 done = 0;
    while (done < cab.size()) {
        const ssize_t w = ::write(fd, cab.constData() + done, size_t(cab.size() - done));
        if (w <= 0) {
            ::close(fd);
            return -1;
        }
        done += w;
    }
    if (fcntl(fd, F_ADD_SEALS, F_SEAL_SHRINK | F_SEAL_GROW | F_SEAL_WRITE | F_SEAL_SEAL) != 0 || lseek(fd, 0, SEEK_SET) != 0) {
        ::close(fd);
        return -1;
    }
    return fd;
}

QString plain(const QString &html) { return QString(html).remove(QRegularExpression(QStringLiteral("<[^>]*>"))).simplified(); }
}

ShopFirmware::ShopFirmware(QObject *parent) : QObject(parent)
{
    if (!qEnvironmentVariableIsSet("ZIRAH_FIRMWARE_SAMPLE"))
        QDBusConnection::systemBus().connect(fwupd::kService, fwupd::kPath, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"),
                                             this, SLOT(fwupdChanged(QString, QVariantMap, QStringList)));
}

ShopFirmware *ShopFirmware::instance()
{
    if (!g_firmware) g_firmware = new ShopFirmware(qApp);
    QJSEngine::setObjectOwnership(g_firmware, QJSEngine::CppOwnership);
    return g_firmware;
}

// Every part fwupd can update, its version and the newest update offered for it (fwupd's "Get…"
// calls answer anyone, without polkit)
ShopFirmware::Read ShopFirmware::readAll()
{
    Read r;
    QDBusConnectionInterface *bi = QDBusConnection::systemBus().interface();
    const QStringList activatable = bi ? bi->activatableServiceNames().value() : QStringList();
    r.service = activatable.contains(fwupd::kService) || (bi && bi->isServiceRegistered(fwupd::kService).value());
    if (!r.service) return r;
    for (const QVariantMap &remote : fwupd::callList(QStringLiteral("GetRemotes"), {}, nullptr))
        if (remote.value(QStringLiteral("Enabled")).toBool()) r.remotes.insert(remote.value(QStringLiteral("RemoteId")).toString(), remote);
    QString error;
    for (const QVariantMap &d : fwupd::callList(QStringLiteral("GetDevices"), {}, &error)) {
        const quint64 f = fwupd::flags(d);
        if (!(f & fwupd::Updatable) || (f & fwupd::Emulated)) continue;
        const QString id = d.value(QStringLiteral("DeviceId")).toString();
        r.devices.insert(id, d);
        QString upError;
        const QList<QVariantMap> ups = fwupd::callList(QStringLiteral("GetUpgrades"), {id}, &upError);
        QVariant update;
        if (!ups.isEmpty()) {
            const QVariantMap rel = ups.first();
            r.releases.insert(id, rel);
            update = QVariantMap{{QStringLiteral("version"), rel.value(QStringLiteral("Version")).toString()},
                                 {QStringLiteral("size"), rel.value(QStringLiteral("Size")).toLongLong()},
                                 {QStringLiteral("summary"), plain(rel.value(QStringLiteral("Summary")).toString())},
                                 {QStringLiteral("description"), plain(rel.value(QStringLiteral("Description")).toString())}};
        } else if (upError.contains(QLatin1String("metadata"), Qt::CaseInsensitive) || upError.contains(QLatin1String("remote"), Qt::CaseInsensitive)) {
            r.problem = upError;
        }
        const uint state = d.value(QStringLiteral("UpdateState")).toUInt();
        QString st = update.isValid() ? QStringLiteral("upd") : QStringLiteral("ok");
        if (state == fwupd::StateFailed || state == fwupd::StateFailedTransient) st = update.isValid() ? QStringLiteral("fail") : QStringLiteral("ok");
        r.parts << QVariantMap{{QStringLiteral("id"), id},
                               {QStringLiteral("name"), d.value(QStringLiteral("Name")).toString()},
                               {QStringLiteral("vendor"), d.value(QStringLiteral("Vendor")).toString()},
                               {QStringLiteral("version"), d.value(QStringLiteral("Version")).toString()},
                               {QStringLiteral("update"), update},
                               {QStringLiteral("live"), !(f & (fwupd::NeedsReboot | fwupd::NeedsShutdown))},
                               {QStringLiteral("requireAc"), bool(f & fwupd::RequireAc)},
                               {QStringLiteral("state"), st},
                               {QStringLiteral("error"), d.value(QStringLiteral("UpdateError")).toString()}};
    }
    // Those with an update first
    std::stable_sort(r.parts.begin(), r.parts.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("update")).isValid() && !b.toMap().value(QStringLiteral("update")).isValid();
    });
    return r;
}

void ShopFirmware::refresh()
{
    const QString sample = qEnvironmentVariable("ZIRAH_FIRMWARE_SAMPLE");
    if (!sample.isEmpty()) {
        QFile f(sample);
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
            m_parts = o.value(QLatin1String("parts")).toArray().toVariantList();
            m_listProblem = o.value(QLatin1String("listProblem")).toString();
        }
        m_service = m_loaded = true;
        emit changed();
        return;
    }
    if (m_reading) {
        m_again = true;
        return;
    }
    m_reading = true;
    emit changed();
    auto *w = new QFutureWatcher<Read>(this);
    connect(w, &QFutureWatcher<Read>::finished, this, [this, w] {
        w->deleteLater();
        const Read r = w->result();
        m_service = r.service;
        m_releases = r.releases;
        m_remotes = r.remotes;
        m_devices = r.devices;
        m_listProblem = r.problem;
        // A part being updated now stays so until fwupd answers
        const QString running = m_job.value(QStringLiteral("done")).toBool() ? QString() : m_job.value(QStringLiteral("id")).toString();
        QVariantList parts = r.parts;
        for (QVariant &v : parts) {
            QVariantMap p = v.toMap();
            if (!running.isEmpty() && p.value(QStringLiteral("id")).toString() == running) p.insert(QStringLiteral("state"), QStringLiteral("run"));
            else if (m_job.value(QStringLiteral("done")).toBool() && m_job.value(QStringLiteral("id")) == p.value(QStringLiteral("id"))
                     && m_job.value(QStringLiteral("error")).toString().isEmpty() && m_job.value(QStringLiteral("kind")) == QLatin1String("install"))
                p.insert(QStringLiteral("state"), QStringLiteral("done"));
            v = p;
        }
        m_parts = parts;
        m_loaded = true;
        m_reading = false;
        emit changed();
        if (m_again) {
            m_again = false;
            refresh();
        }
    });
    w->setFuture(QtConcurrent::run(&ShopFirmware::readAll));
}

void ShopFirmware::setJob(const QVariantMap &job)
{
    m_job = job;
    emit changed();
}

void ShopFirmware::clearJob()
{
    m_job.clear();
    emit changed();
    refresh();
}

void ShopFirmware::look()
{
    if (!m_job.isEmpty() && !m_job.value(QStringLiteral("done")).toBool()) return;
    if (qEnvironmentVariableIsSet("ZIRAH_FIRMWARE_SAMPLE")) return;
    setJob({{QStringLiteral("kind"), QStringLiteral("look")}});
    auto *p = new QProcess(this);
    p->setProcessChannelMode(QProcess::MergedChannels);
    connect(p, &QProcess::finished, this, [this, p](int code, QProcess::ExitStatus st) {
        const QString out = QString::fromUtf8(p->readAll()).trimmed();
        p->deleteLater();
        // 2: nothing new (fwupdmgr's "no updates"), fine
        const bool ok = st == QProcess::NormalExit && (code == 0 || code == 2);
        setJob({{QStringLiteral("kind"), QStringLiteral("look")}, {QStringLiteral("done"), true},
                {QStringLiteral("error"), ok ? QString() : tr("fwupd couldn’t get the makers’ list: %1").arg(out.section(u'\n', -1))}});
        refresh();
    });
    connect(p, &QProcess::errorOccurred, this, [this, p](QProcess::ProcessError e) {
        if (e != QProcess::FailedToStart) return;
        p->deleteLater();
        setJob({{QStringLiteral("kind"), QStringLiteral("look")}, {QStringLiteral("done"), true}, {QStringLiteral("error"), tr("fwupd isn’t installed.")}});
    });
    p->start(QStringLiteral("fwupdmgr"), {QStringLiteral("refresh"), QStringLiteral("--force"), QStringLiteral("--no-unreported-check")});
}

void ShopFirmware::update(const QString &id)
{
    if (!RepairShop::instance()->firmware()) return;
    if (!m_job.isEmpty() && !m_job.value(QStringLiteral("done")).toBool()) return;
    if (qEnvironmentVariableIsSet("ZIRAH_FIRMWARE_SAMPLE")) return;
    const QVariantMap r = m_releases.value(id);
    // Where the cabinet file is: a full address, or one beside its remote's list (as fwupd builds it)
    QString url;
    for (QString l : fwupd::strings(r.value(QStringLiteral("Locations")))) {
        if (!l.contains(QLatin1String("://"))) {
            const QVariantMap remote = m_remotes.value(r.value(QStringLiteral("RemoteId")).toString());
            const QString base = remote.value(QStringLiteral("FirmwareBaseUri")).toString();
            const QString list = remote.value(remote.contains(QStringLiteral("Uri")) ? QStringLiteral("Uri") : QStringLiteral("MetadataUri")).toString();
            const QString rel = l.startsWith(QLatin1String("./")) ? l.mid(2) : l;
            if (!base.isEmpty()) l = base + u'/' + QFileInfo(l).fileName();
            else if (!list.isEmpty()) l = list.left(list.lastIndexOf(u'/') + 1) + rel;
        }
        if (l.startsWith(QLatin1String("https://"))) {
            url = l;
            break;
        }
    }
    const QStringList sums = fwupd::checksums(r);
    if (url.isEmpty() || sums.isEmpty()) {
        setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("done"), true},
                {QStringLiteral("error"), tr("fwupd’s list doesn’t say where this update is. Look again.")}});
        return;
    }
    setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("percent"), 0}});
    refresh();
    QNetworkRequest req{QUrl(url)};
    req.setHeader(QNetworkRequest::UserAgentHeader, QStringLiteral("Zirah firmware updates"));
    req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
    QNetworkReply *reply = m_net.get(req);
    connect(reply, &QNetworkReply::downloadProgress, this, [this, id, reply](qint64 got, qint64 total) {
        if (got > kMostCab) reply->abort();
        if (total > 0) setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("percent"), int(got * 100 / total)}});
    });
    connect(reply, &QNetworkReply::finished, this, [this, reply, id, sums] {
        reply->deleteLater();
        const QByteArray cab = reply->readAll();
        if (reply->error() != QNetworkReply::NoError || cab.isEmpty()) {
            setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("done"), true},
                    {QStringLiteral("error"), tr("The update didn’t download: %1").arg(reply->errorString())}});
            refresh();
            return;
        }
        const QString sha256 = QString::fromLatin1(QCryptographicHash::hash(cab, QCryptographicHash::Sha256).toHex());
        const QString sha1 = QString::fromLatin1(QCryptographicHash::hash(cab, QCryptographicHash::Sha1).toHex());
        if (!sums.contains(sha256) && !sums.contains(sha1)) {
            setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("download")}, {QStringLiteral("done"), true},
                    {QStringLiteral("error"), tr("The file that came isn’t the one fwupd’s list names, so it wasn’t used.")}});
            refresh();
            return;
        }
        install(id, cab);
    });
}

// fwupd's own Install, as the shop's account: polkit decides (fwupd's actions)
void ShopFirmware::install(const QString &id, const QByteArray &cab)
{
    const QVariantMap device = m_devices.value(id);
    const QString name = device.value(QStringLiteral("Name")).toString();
    const QString from = device.value(QStringLiteral("Version")).toString();
    const QString to = m_releases.value(id).value(QStringLiteral("Version")).toString();
    const int fd = sealedCopy(cab);
    if (fd < 0) {
        setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("install")}, {QStringLiteral("done"), true},
                {QStringLiteral("error"), tr("The update couldn’t be kept in memory.")}});
        return;
    }
    setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("install")}, {QStringLiteral("percent"), 0}});
    QDBusMessage m = QDBusMessage::createMethodCall(fwupd::kService, fwupd::kPath, fwupd::kInterface, QStringLiteral("Install"));
    const QVariantMap options{{QStringLiteral("reason"), QStringLiteral("user-action")}, {QStringLiteral("filename"), QStringLiteral("firmware.cab")}};
    m.setArguments({id, QVariant::fromValue(QDBusUnixFileDescriptor(fd)), options});
    m.setInteractiveAuthorizationAllowed(true);
    ::close(fd);   // (the message holds its own copy)
    // Some parts take many minutes (a dock's several chips one after another)
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, 60 * 60 * 1000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, id, name, from, to] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        QString error;
        if (r.type() == QDBusMessage::ErrorMessage) {
            const QString n = r.errorName();
            error = n == QLatin1String("org.freedesktop.fwupd.AuthFailed") || n.startsWith(QLatin1String("org.freedesktop.PolicyKit1.Error"))
                            || n == QLatin1String("org.freedesktop.DBus.Error.AccessDenied")
                        ? tr("Firmware updates aren’t allowed for this lending.")
                        : r.errorMessage().isEmpty() ? tr("fwupd didn’t answer.") : r.errorMessage();
        }
        setJob({{QStringLiteral("id"), id}, {QStringLiteral("kind"), QStringLiteral("install")}, {QStringLiteral("done"), true}, {QStringLiteral("error"), error},
                {QStringLiteral("from"), from}, {QStringLiteral("to"), to}});
        RepairShop::instance()->recordFirmware(name, id, from, to, error);
        refresh();
    });
}

void ShopFirmware::fwupdChanged(const QString &interface, const QVariantMap &props, const QStringList &)
{
    if (interface != fwupd::kInterface || m_job.value(QStringLiteral("kind")) != QLatin1String("install") || m_job.value(QStringLiteral("done")).toBool()) return;
    if (!props.contains(QStringLiteral("Percentage"))) return;
    QVariantMap j = m_job;
    j.insert(QStringLiteral("percent"), int(props.value(QStringLiteral("Percentage")).toUInt()));
    setJob(j);
}
