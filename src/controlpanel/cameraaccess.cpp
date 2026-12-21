#include "cameraaccess.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusReply>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>

namespace
{
QString rulesPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/camera-access.json");
}

QVariantMap readRules()
{
    QFile f(rulesPath());
    if (!f.open(QIODevice::ReadOnly)) return {};
    return QJsonDocument::fromJson(f.read(1 << 16)).object().toVariantMap();
}

QDBusMessage store(const QString &method)
{
    return QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.impl.portal.PermissionStore"),
                                          QStringLiteral("/org/freedesktop/impl/portal/PermissionStore"),
                                          QStringLiteral("org.freedesktop.impl.portal.PermissionStore"), method);
}

// A desktop id's name (Store apps: Flatpak's exported entries)
QString appName(const QString &id)
{
    for (const QString &dir : QStandardPaths::standardLocations(QStandardPaths::ApplicationsLocation)
                                  + QStringList{QStringLiteral("/var/lib/flatpak/exports/share/applications")}) {
        const QString path = dir + u'/' + id + QStringLiteral(".desktop");
        if (!QFileInfo::exists(path)) continue;
        QSettings d(path, QSettings::IniFormat);
        const QString n = d.value(QStringLiteral("Desktop Entry/Name")).toString();
        if (!n.isEmpty()) return n;
    }
    return id.section(u'.', -1);
}
}

CameraAccess::CameraAccess(QObject *parent) : QObject(parent) { refresh(); }

void CameraAccess::refresh()
{
    QVariantList apps;
    apps << QVariantMap{{"key", "zirah"}, {"name", tr("Zirah Camera")}, {"kind", "zirah"}, {"answer", "allow"},
                        {"sub", tr("Came with Zirah · doesn't ask at Standard")}};
    const QVariantMap rules = readRules();
    // Firefox first, then the other programs that have an answer
    apps << QVariantMap{{"key", "firefox-esr"}, {"name", QStringLiteral("Firefox")}, {"kind", "program"},
                        {"answer", rules.value(QStringLiteral("firefox-esr"), QStringLiteral("ask")).toString()},
                        {"sub", tr("Program · each website asks in Firefox")}};
    for (auto it = rules.cbegin(); it != rules.cend(); ++it) {
        if (it.key() == QLatin1String("firefox-esr") || it.key().startsWith(QLatin1String("zirah-"))) continue;
        apps << QVariantMap{{"key", it.key()}, {"name", it.key()}, {"kind", "program"}, {"answer", it.value().toString()},
                            {"sub", tr("Program · asked through PipeWire")}};
    }
    // Store apps: the camera portal's own list
    QDBusMessage lookup = store(QStringLiteral("Lookup"));
    lookup << QStringLiteral("devices") << QStringLiteral("camera");
    const QDBusMessage r = QDBusConnection::sessionBus().call(lookup, QDBus::Block, 2000);
    if (r.type() == QDBusMessage::ReplyMessage && !r.arguments().isEmpty()) {
        const QDBusArgument arg = r.arguments().first().value<QDBusArgument>();
        QMap<QString, QStringList> perms;
        arg >> perms;
        for (auto it = perms.cbegin(); it != perms.cend(); ++it)
            apps << QVariantMap{{"key", it.key()}, {"name", appName(it.key())}, {"kind", "store"},
                                {"answer", it.value().contains(QStringLiteral("yes")) ? QStringLiteral("allow") : QStringLiteral("deny")},
                                {"sub", tr("Store app · through the camera portal")}};
    }
    apps << QVariantMap{{"key", "boxes"}, {"name", tr("Linux boxes")}, {"kind", "box"}, {"answer", "box"},
                        {"sub", tr("Without asking, as you chose; Lockers' switch takes the camera away. At Strict: refused.")}};
    if (apps != m_apps) {
        m_apps = apps;
        emit changed();
    }
}

void CameraAccess::setAnswer(const QString &key, const QString &kind, const QString &answer)
{
    if (kind == QLatin1String("program")) {
        QVariantMap rules = readRules();
        if (answer == QLatin1String("ask")) rules.remove(key);
        else rules.insert(key, answer == QLatin1String("allow") ? QStringLiteral("allow") : QStringLiteral("deny"));
        QDir().mkpath(QFileInfo(rulesPath()).path());
        QSaveFile f(rulesPath());
        if (f.open(QIODevice::WriteOnly)) {
            f.write(QJsonDocument(QJsonObject::fromVariantMap(rules)).toJson());
            f.commit();
        }
    } else if (kind == QLatin1String("store")) {
        QDBusMessage m = store(answer == QLatin1String("ask") ? QStringLiteral("DeletePermission") : QStringLiteral("SetPermission"));
        if (answer == QLatin1String("ask")) m << QStringLiteral("devices") << QStringLiteral("camera") << key;
        else m << QStringLiteral("devices") << true << QStringLiteral("camera") << key
               << QStringList{answer == QLatin1String("allow") ? QStringLiteral("yes") : QStringLiteral("no")};
        QDBusConnection::sessionBus().call(m, QDBus::Block, 2000);
    }
    refresh();
}
