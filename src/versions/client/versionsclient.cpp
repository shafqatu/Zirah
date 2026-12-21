#include "versionsclient.h"

#include "passwordwait.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QPointer>
#include <QQmlEngine>
#include <QTimer>

#include <fcntl.h>
#include <unistd.h>

namespace
{
const QString kService = QStringLiteral("org.zirah.Versions");
const QString kObject = QStringLiteral("/org/zirah/Versions");
const QString kInterface = QStringLiteral("org.zirah.Versions1");
constexpr int kWait = 20000;

QPointer<VersionsClient> g_instance;

QString sample() { return qEnvironmentVariable("ZIRAH_VERSIONS_SAMPLE"); }
QString sampleFolder(const QString &path) { return sample() + u'/' + QFileInfo(path).fileName(); }
QJsonObject object(const QVariant &v) { return QJsonDocument::fromJson(v.toString().toUtf8()).object(); }
}

VersionsClient::VersionsClient(QObject *parent) : QObject(parent)
{
    if (!g_instance) g_instance = this;
    if (!sample().isEmpty()) return;
    QDBusConnection::systemBus().connect(kService, kObject, kInterface, QStringLiteral("Changed"), this, SLOT(onChanged(uint)));
}

VersionsClient *VersionsClient::instance()
{
    if (!g_instance) g_instance = new VersionsClient;
    return g_instance;
}

void VersionsClient::onChanged(uint uid)
{
    if (uid != 0 && uid != ::getuid()) return;   // (0: the keeping rule went over everyone's)
    emit changed();
    if (!m_status.isEmpty()) refresh();
}

void VersionsClient::ask(const QString &method, const QVariantList &args, int timeout, QObject *context, std::function<void(const QVariant &, const QString &)> answer)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kObject, kInterface, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::systemBus().asyncCall(m, timeout), context ? context : this);
    connect(w, &QDBusPendingCallWatcher::finished, w, [w, answer = std::move(answer)] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        if (r.type() == QDBusMessage::ErrorMessage) {
            const bool gone = r.errorName() == QLatin1String("org.freedesktop.DBus.Error.ServiceUnknown") || r.errorName() == QLatin1String("org.freedesktop.DBus.Error.NoReply");
            answer({}, gone ? tr("Older versions aren’t available right now.")
                       : r.type() == QDBusMessage::ErrorMessage && QDBusError(r).type() == QDBusError::AccessDenied ? tr("Nothing was changed.") : r.errorMessage());
            return;
        }
        answer(r.arguments().value(0), {});
    });
}

QString VersionsClient::home() { return QDir::homePath(); }

void VersionsClient::refresh()
{
    if (!sample().isEmpty()) {
        QFile f(sample() + QLatin1String("/status.json"));
        if (f.open(QIODevice::ReadOnly)) m_status = QJsonDocument::fromJson(f.readAll()).object().toVariantMap();
        emit statusChanged();
        return;
    }
    ask(QStringLiteral("Status"), {}, kWait, this, [this](const QVariant &v, const QString &why) {
        if (!why.isEmpty()) return;
        m_status = object(v).toVariantMap();
        emit statusChanged();
    });
}

void VersionsClient::setChoice(const QVariantMap &choice, const QJSValue &callback)
{
    if (!sample().isEmpty()) {
        for (auto it = choice.cbegin(); it != choice.cend(); ++it) m_status.insert(it.key(), it.value());
        emit statusChanged();
        return;
    }
    ++m_asking;
    emit statusChanged();
    ask(QStringLiteral("SetChoice"), {QString::fromUtf8(QJsonDocument(QJsonObject::fromVariantMap(choice)).toJson(QJsonDocument::Compact))},
        ZirahPassword::kCallerWaitMs, this, [this, callback](const QVariant &, const QString &why) {
            --m_asking;
            refresh();
            emit statusChanged();
            if (callback.isCallable()) callback.call({why});
        });
}

void VersionsClient::deleteAll(const QJSValue &callback)
{
    ++m_asking;
    emit statusChanged();
    ask(QStringLiteral("DeleteAll"), {}, ZirahPassword::kCallerWaitMs, this, [this, callback](const QVariant &, const QString &why) {
        --m_asking;
        refresh();
        emit statusChanged();
        if (callback.isCallable()) callback.call({why});
    });
}

void VersionsClient::list(const QString &path, QObject *context, std::function<void(const QJsonObject &, const QString &)> answer)
{
    if (!sample().isEmpty()) {
        QJsonArray all;
        const QFileInfo now(path);
        for (const QFileInfo &f : QDir(sampleFolder(path)).entryInfoList(QDir::Files, QDir::Name))
            if (f.fileName().toLongLong() > 0) all += QJsonObject{{"id", f.fileName().toLongLong()}, {"time", f.fileName().toLongLong()}, {"size", f.size()}};
        QTimer::singleShot(0, context, [answer = std::move(answer), all] { answer({{"on", true}, {"days", 30}, {"why", QString()}, {"versions", all}}, {}); });
        return;
    }
    ask(QStringLiteral("List"), {path}, kWait, context, [answer = std::move(answer)](const QVariant &v, const QString &why) { answer(object(v), why); });
}

void VersionsClient::keep(const QString &path, QObject *context, std::function<void(qint64)> answer)
{
    if (!sample().isEmpty()) {
        const qint64 id = QDateTime::currentMSecsSinceEpoch();
        const bool ok = QFile::copy(path, sampleFolder(path) + u'/' + QString::number(id));
        QTimer::singleShot(0, context, [answer = std::move(answer), id, ok] { answer(ok ? id : 0); });
        return;
    }
    // (a big file takes a while to copy)
    ask(QStringLiteral("Keep"), {path}, 120000, context, [answer = std::move(answer)](const QVariant &v, const QString &) { answer(v.toLongLong()); });
}

void VersionsClient::forgetFile(const QString &path, QObject *context, std::function<void(const QString &)> answer)
{
    if (!sample().isEmpty()) {
        QDir(sampleFolder(path)).removeRecursively();
        QTimer::singleShot(0, context, [answer = std::move(answer)] { answer({}); });
        return;
    }
    ask(QStringLiteral("ForgetFile"), {path}, kWait, context, [answer = std::move(answer)](const QVariant &, const QString &why) { answer(why); });
}

int VersionsClient::open(const QString &path, qint64 id)
{
    if (!sample().isEmpty()) return ::open(QFile::encodeName(sampleFolder(path) + u'/' + QString::number(id)).constData(), O_RDONLY | O_CLOEXEC);
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kObject, kInterface, QStringLiteral("Open"));
    m << qlonglong(id);
    const QDBusReply<QDBusUnixFileDescriptor> r = QDBusConnection::systemBus().call(m, QDBus::Block, kWait);
    return r.isValid() && r.value().isValid() ? ::fcntl(r.value().fileDescriptor(), F_DUPFD_CLOEXEC, 3) : -1;
}

VersionsClient *registerVersions(QQmlEngine &engine)
{
    VersionsClient *client = VersionsClient::instance();
    QJSEngine::setObjectOwnership(client, QJSEngine::CppOwnership);
    Q_UNUSED(engine)
    qmlRegisterSingletonInstance("Zirah.Versions", 1, 0, "Versions", client);
    return client;
}
