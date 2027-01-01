#include "castsettings.h"

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QFileSystemWatcher>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QStandardPaths>

namespace {
const QString kService = QStringLiteral("org.zirah.Cast");
const QString kPath = QStringLiteral("/org/zirah/Cast");

QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/cast.json");
}

QJsonObject readFile()
{
    QFile f(settingsPath());
    return f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
}
}

CastSettings::CastSettings(QObject *parent) : QObject(parent)
{
    // The file is written whole, a new one each time (the service's and
    // ours): the folder is watched too
    m_watch = new QFileSystemWatcher(this);
    QDir().mkpath(QFileInfo(settingsPath()).path());
    m_watch->addPath(QFileInfo(settingsPath()).path());
    connect(m_watch, &QFileSystemWatcher::directoryChanged, this, &CastSettings::readSettings);
    connect(m_watch, &QFileSystemWatcher::fileChanged, this, &CastSettings::readSettings);
    readSettings();
    QDBusConnection::sessionBus().connect(kService, kPath, kService, QStringLiteral("Changed"), this, SLOT(refresh()));
}

CastSettings::~CastSettings()
{
    if (m_watching) watch(false);
}

CastSettings *CastSettings::create(QQmlEngine *, QJSEngine *)
{
    return new CastSettings;
}

bool CastSettings::service() const
{
    if (!qEnvironmentVariableIsEmpty("ZIRAH_CAST_SAMPLE") && !qEnvironmentVariableIsEmpty("ZIRAH_SNAPSHOT")) return true;
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    return bus && (bus->isServiceRegistered(kService) || bus->activatableServiceNames().value().contains(kService));
}

bool CastSettings::running() const
{
    QDBusConnectionInterface *bus = QDBusConnection::sessionBus().interface();
    return bus && bus->isServiceRegistered(kService);
}

void CastSettings::readSettings()
{
    const QJsonObject o = readFile();
    if (QFile::exists(settingsPath()) && !m_watch->files().contains(settingsPath())) m_watch->addPath(settingsPath());
    const bool on = o.value(QLatin1String("on")).toBool(true);
    const QString s = o.value(QLatin1String("sound")).toString();
    const QString sound = s == QLatin1String("both") || s == QLatin1String("here") ? s : QStringLiteral("tv");
    const bool pointer = o.value(QLatin1String("pointer")).toBool(true);
    if (on == m_on && sound == m_sound && pointer == m_pointer) return;
    const bool turned = on != m_on;
    m_on = on;
    m_sound = sound;
    m_pointer = pointer;
    emit settingsChanged();
    // Turned on or off (here or anywhere): start or stop looking
    if (turned && m_watching) {
        if (m_on) call(QStringLiteral("Look"), {true});
        refresh();
    }
}

void CastSettings::write(const QString &key, const QJsonValue &value)
{
    // What else the file holds (the screens added by address) stays
    QJsonObject o = readFile();
    o.insert(key, value);
    QSaveFile f(settingsPath());
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(o).toJson(QJsonDocument::Indented));
        f.commit();
    }
    readSettings();
}

void CastSettings::call(const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, method);
    m.setArguments(args);
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(m), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, method] {
        w->deleteLater();
        const QDBusMessage r = w->reply();
        const bool failed = r.type() == QDBusMessage::ErrorMessage;
        const QString was = m_error;
        m_error = failed && method != QLatin1String("Look") ? r.errorMessage() : QString();
        if (method == QLatin1String("AddScreen") && !failed) emit added(r.arguments().value(0).toString());
        if (m_error != was) emit changed();
        if (method != QLatin1String("Look")) refresh();
    });
}

void CastSettings::setOn(bool on)
{
    if (on == m_on) return;
    // The service, if it runs, stops what is cast and keeps it in the file;
    // if not, the file alone says so and it reads that when it starts
    if (running()) {
        QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("SetOn"));
        m << on;
        QDBusConnection::sessionBus().call(m, QDBus::Block, 3000);
    }
    write(QStringLiteral("on"), on);
    if (!on) {
        m_screens.clear();
        m_sessions.clear();
        m_looking = false;
        emit changed();
    }
}

void CastSettings::setSound(const QString &where)
{
    if (where == QLatin1String("tv") || where == QLatin1String("both") || where == QLatin1String("here")) write(QStringLiteral("sound"), where);
}

void CastSettings::setPointer(bool on)
{
    write(QStringLiteral("pointer"), on);
}

void CastSettings::watch(bool on)
{
    if (on == m_watching) return;
    m_watching = on;
    // Off: nothing is asked of the service, so it doesn't start
    if (!m_on) return;
    if (on || running()) call(QStringLiteral("Look"), {on});
    if (on) refresh();
}

void CastSettings::refresh()
{
    if (!m_watching || !m_on) return;
    // Pictures of the page (with ZIRAH_SNAPSHOT): made-up screens and casts
    // from a file, {screens: [...], sessions: [...]}, instead of the service's
    if (const QString sample = qEnvironmentVariable("ZIRAH_CAST_SAMPLE"); !sample.isEmpty() && !qEnvironmentVariableIsEmpty("ZIRAH_SNAPSHOT")) {
        QFile f(sample);
        const QJsonObject o = f.open(QIODevice::ReadOnly) ? QJsonDocument::fromJson(f.readAll()).object() : QJsonObject();
        m_screens = o.value(QLatin1String("screens")).toArray().toVariantList();
        m_sessions = o.value(QLatin1String("sessions")).toArray().toVariantList();
        m_looking = true;
        emit changed();
        return;
    }
    auto ask = [this](const QString &method, auto done) {
        auto *w = new QDBusPendingCallWatcher(
            QDBusConnection::sessionBus().asyncCall(QDBusMessage::createMethodCall(kService, kPath, kService, method)), this);
        connect(w, &QDBusPendingCallWatcher::finished, this, [w, done] {
            w->deleteLater();
            QDBusPendingReply<QString> r = *w;
            if (!r.isError()) done(QJsonDocument::fromJson(r.value().toUtf8()));
        });
    };
    ask(QStringLiteral("Screens"), [this](const QJsonDocument &d) {
        if (!m_on) return;
        m_screens = d.array().toVariantList();
        emit changed();
    });
    ask(QStringLiteral("Status"), [this](const QJsonDocument &d) {
        if (!m_on) return;
        const QJsonObject o = d.object();
        m_sessions = o.value(QLatin1String("sessions")).toArray().toVariantList();
        m_looking = o.value(QLatin1String("looking")).toBool();
        emit changed();
    });
}

void CastSettings::addScreen(const QString &address)
{
    if (!address.trimmed().isEmpty()) call(QStringLiteral("AddScreen"), {address.trimmed()});
}

void CastSettings::forgetScreen(const QString &id)
{
    call(QStringLiteral("ForgetScreen"), {id});
}

void CastSettings::stopAll()
{
    if (running()) call(QStringLiteral("StopAll"), {});
}

void CastSettings::openCast()
{
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Shell"), QStringLiteral("/org/zirah/Shell"),
                                                    QStringLiteral("org.zirah.Shell"), QStringLiteral("TogglePanel"));
    m << QStringLiteral("cast");
    QDBusConnection::sessionBus().asyncCall(m);
}
