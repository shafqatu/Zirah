#include "notification.h"
#include "appinfo.h"
#include "opener.h"

#include <QCryptographicHash>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDir>
#include <QFile>
#include <QMimeDatabase>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QUrl>

#include <unistd.h>

namespace portal
{
namespace
{
const QString kService = QStringLiteral("org.freedesktop.Notifications");
const QString kPath = QStringLiteral("/org/freedesktop/Notifications");
constexpr qint64 kMaxIcon = 4 << 20;

QString iconDir()
{
    const QString runtime = QStandardPaths::writableLocation(QStandardPaths::RuntimeLocation);
    return (runtime.isEmpty() ? QDir::tempPath() : runtime) + QStringLiteral("/zirah-portal-notes");
}

// A picture the app sent, kept as a file the shell can read; "" if it isn't one
QString keepPicture(const QByteArray &data)
{
    if (data.isEmpty() || data.size() > kMaxIcon) return {};
    static QMimeDatabase db;
    const QMimeType type = db.mimeTypeForData(data);
    if (!type.name().startsWith(QLatin1String("image/"))) return {};
    QDir().mkpath(iconDir());
    const QString path = iconDir() + QLatin1Char('/') + QString::fromLatin1(QCryptographicHash::hash(data, QCryptographicHash::Sha256).toHex().left(24))
                       + QLatin1Char('.') + (type.preferredSuffix().isEmpty() ? QStringLiteral("png") : type.preferredSuffix());
    if (!QFile::exists(path)) {
        QFile f(path);
        if (!f.open(QIODevice::WriteOnly)) return {};
        f.write(data);
    }
    return path;
}

// The icon (sv): themed names, a picture (by file descriptor, or bytes in version 1), a file
void readIcon(const QVariant &v, QString *themed, QString *picture)
{
    if (!v.canConvert<QDBusArgument>()) return;
    const QDBusArgument arg = v.value<QDBusArgument>();
    QString kind;
    QDBusVariant value;
    arg.beginStructure();
    arg >> kind >> value;
    arg.endStructure();
    const QVariant inner = value.variant();
    if (kind == QLatin1String("themed")) {
        QStringList names = inner.toStringList();
        if (names.isEmpty() && inner.canConvert<QDBusArgument>()) names = qdbus_cast<QStringList>(inner.value<QDBusArgument>());
        if (!names.isEmpty()) *themed = names.first();
    } else if (kind == QLatin1String("file-descriptor")) {
        const QDBusUnixFileDescriptor fd = inner.value<QDBusUnixFileDescriptor>();
        if (!fd.isValid()) return;
        QFile f;
        const int own = ::dup(fd.fileDescriptor());
        if (own < 0 || !f.open(own, QIODevice::ReadOnly, QFileDevice::AutoCloseHandle)) {
            if (own >= 0) ::close(own);
            return;
        }
        *picture = keepPicture(f.read(kMaxIcon + 1));
    } else if (kind == QLatin1String("bytes")) {
        *picture = keepPicture(inner.toByteArray());
    } else if (kind == QLatin1String("file")) {
        const QUrl url(inner.toString());
        if (url.isLocalFile()) *picture = url.toLocalFile();
    }
}

QVariant unwrap(const QVariant &v)
{
    return v.canConvert<QDBusVariant>() && v.metaType() == QMetaType::fromType<QDBusVariant>() ? v.value<QDBusVariant>().variant() : v;
}
}

NotificationPortal::NotificationPortal(AppsContext *ctx, QObject *parent) : QObject(parent), m_ctx(ctx)
{
    QDBusConnection bus = m_ctx->portal.bus;
    bus.connect(kService, kPath, kService, QStringLiteral("ActionInvoked"), this, SLOT(onActionInvoked(uint, QString)));
    bus.connect(kService, kPath, kService, QStringLiteral("ActivationToken"), this, SLOT(onActivationToken(uint, QString)));
    bus.connect(kService, kPath, kService, QStringLiteral("NotificationClosed"), this, SLOT(onClosed(uint, uint)));
}

void NotificationPortal::add(const QDBusMessage &call, const QString &appId, const QString &id, const QVariantMap &n)
{
    if (!acceptNow(m_ctx->portal, call)) return;
    QDBusConnection bus = m_ctx->portal.bus;
    if (!m_asked) {
        m_asked = true;
        const QDBusReply<QStringList> caps = bus.call(QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("GetCapabilities")), QDBus::Block, 2000);
        m_markup = caps.isValid() && caps.value().contains(QStringLiteral("body-markup"));
    }

    const QString key = appId + QLatin1Char('\n') + id;
    Shown shown;
    shown.appId = appId;
    shown.id = id;

    QString body = n.value(QStringLiteral("body")).toString();
    const QString markup = n.value(QStringLiteral("markup-body")).toString();
    if (!markup.isEmpty()) {
        if (m_markup) body = markup;
        else {
            // The shell shows plain text: the words without the tags
            QString plain = markup;
            plain.remove(QRegularExpression(QStringLiteral("<[^>]*>")));
            body = plain.replace(QStringLiteral("&lt;"), QStringLiteral("<")).replace(QStringLiteral("&gt;"), QStringLiteral(">"))
                        .replace(QStringLiteral("&quot;"), QStringLiteral("\"")).replace(QStringLiteral("&apos;"), QStringLiteral("'"))
                        .replace(QStringLiteral("&amp;"), QStringLiteral("&"));
        }
    }

    QString themed, picture;
    readIcon(n.value(QStringLiteral("icon")), &themed, &picture);
    shown.iconFile = picture.startsWith(iconDir()) ? picture : QString();
    // The app's own icon by default (its desktop file), else the one it sent
    const DesktopEntry entry = DesktopEntries::byId(appId);
    QString appIcon = !themed.isEmpty() ? themed : (picture.isEmpty() ? (entry.valid() ? entry.icon : appId) : QString());

    QVariantMap hints;
    if (!appId.isEmpty()) hints.insert(QStringLiteral("desktop-entry"), appId);
    if (!picture.isEmpty()) hints.insert(QStringLiteral("image-path"), picture);
    const QString priority = n.value(QStringLiteral("priority")).toString();
    hints.insert(QStringLiteral("urgency"), QVariant::fromValue<uchar>(priority == QLatin1String("low") ? 0 : (priority == QLatin1String("urgent") ? 2 : 1)));
    const QString category = n.value(QStringLiteral("category")).toString();
    if (!category.isEmpty()) hints.insert(QStringLiteral("category"), category);
    const QStringList display = n.value(QStringLiteral("display-hint")).toStringList();
    if (display.contains(QStringLiteral("transient"))) hints.insert(QStringLiteral("transient"), true);
    if (display.contains(QStringLiteral("persistent"))) hints.insert(QStringLiteral("resident"), true);

    // Actions: the click on the notification ("default") and the buttons
    QStringList actions;
    {
        Action a;
        a.name = n.value(QStringLiteral("default-action")).toString();
        if (n.contains(QStringLiteral("default-action-target"))) {
            a.target = unwrap(n.value(QStringLiteral("default-action-target")));
            a.hasTarget = true;
        }
        shown.actions.insert(QStringLiteral("default"), a);
        actions << QStringLiteral("default") << QString();
    }
    QList<QVariantMap> buttons;
    const QVariant b = n.value(QStringLiteral("buttons"));
    if (b.canConvert<QDBusArgument>()) buttons = qdbus_cast<QList<QVariantMap>>(b.value<QDBusArgument>());
    for (int i = 0; i < buttons.size() && i < 3; ++i) {
        const QVariantMap &button = buttons.at(i);
        Action a;
        a.name = button.value(QStringLiteral("action")).toString();
        if (button.contains(QStringLiteral("target"))) {
            a.target = unwrap(button.value(QStringLiteral("target")));
            a.hasTarget = true;
        }
        const QString k = QStringLiteral("b%1").arg(i);
        shown.actions.insert(k, a);
        actions << k << button.value(QStringLiteral("label")).toString();
    }

    const QString name = entry.valid() && !entry.name.isEmpty() ? entry.name : appName(appId);
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("Notify"));
    m << name << m_ids.value(key, 0u) << appIcon << n.value(QStringLiteral("title")).toString() << body << actions << hints << -1;
    const QDBusReply<uint> reply = bus.call(m, QDBus::Block, 3000);
    if (!reply.isValid()) {
        qWarning("xdg-desktop-portal-zirah-apps: notification for %s not shown: %s", qPrintable(appId), qPrintable(reply.error().message()));
        return;
    }
    const uint serverId = reply.value();
    // An update replaces the old one: its picture goes unless it is the same
    if (const auto old = m_shown.constFind(serverId); old != m_shown.cend() && !old->iconFile.isEmpty() && old->iconFile != shown.iconFile)
        QFile::remove(old->iconFile);
    m_ids.insert(key, serverId);
    m_shown.insert(serverId, shown);
}

void NotificationPortal::remove(const QDBusMessage &call, const QString &appId, const QString &id)
{
    if (!acceptNow(m_ctx->portal, call)) return;
    const QString key = appId + QLatin1Char('\n') + id;
    const uint serverId = m_ids.value(key, 0);
    if (!serverId) return;
    QDBusMessage m = QDBusMessage::createMethodCall(kService, kPath, kService, QStringLiteral("CloseNotification"));
    m << serverId;
    m_ctx->portal.bus.call(m, QDBus::NoBlock);
}

void NotificationPortal::onActivationToken(uint serverId, const QString &token)
{
    if (auto it = m_shown.find(serverId); it != m_shown.end()) it->token = token;
}

void NotificationPortal::onActionInvoked(uint serverId, const QString &key)
{
    const auto it = m_shown.constFind(serverId);
    if (it == m_shown.cend()) return;
    const Action a = it->actions.value(key);
    if (a.name.isEmpty()) {
        // A click with no action of the app's own: the app comes forward
        if (key == QLatin1String("default") && !it->appId.isEmpty()) zirah::launchApp(it->appId);
        return;
    }
    QVariantList parameter;
    if (a.hasTarget) parameter << a.target;
    QVariantMap platform;
    if (!it->token.isEmpty()) platform.insert(QStringLiteral("activation-token"), it->token);
    parameter << platform;
    emit actionInvoked(it->appId, it->id, a.name, parameter);
}

void NotificationPortal::onClosed(uint serverId, uint)
{
    const auto it = m_shown.find(serverId);
    if (it == m_shown.end()) return;
    if (!it->iconFile.isEmpty()) QFile::remove(it->iconFile);
    m_ids.remove(it->appId + QLatin1Char('\n') + it->id);
    m_shown.erase(it);
}
}
