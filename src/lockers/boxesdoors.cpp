// A box's doors on its page in Lockers (0.9.7: "Doors in its walls"): what
// zirah-box-doors (boxdoors.cpp) says each door did, and the box's own
// keyring's items as the keyring lists them (names only, never a secret).
#include "aiapps.h"
#include "boxes.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QFile>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QStandardPaths>

// GLib's headers have struct fields called "signals", Qt's keyword
#undef signals
#include <gio/gio.h>
#define signals Q_SIGNALS

namespace lockers
{
namespace
{
const QString kDoors = QStringLiteral("org.zirah.BoxDoors");
const QString kDoorsPath = QStringLiteral("/org/zirah/BoxDoors");
const QString kKeyring = QStringLiteral("org.zirah.Keyring");
const QString kKeyringPath = QStringLiteral("/org/zirah/Keyring");

QDBusMessage doorsCall(const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kDoors, kDoorsPath, kDoors, method);
    m.setArguments(args);
    return m;
}
QDBusMessage keyringCall(const QString &method, const QVariantList &args)
{
    QDBusMessage m = QDBusMessage::createMethodCall(kKeyring, kKeyringPath, kKeyring, method);
    m.setArguments(args);
    m.setAutoStartService(false);
    return m;
}

// Where web links from boxes open: the person's browser (Firefox, unless they chose another)
QString browserName()
{
    GAppInfo *app = g_app_info_get_default_for_uri_scheme("https");
    if (!app) return {};
    const QString name = QString::fromUtf8(g_app_info_get_display_name(app));
    g_object_unref(app);
    return name;
}

// An apps box's last install: what it left out (zirah-apps-box, "no recommended packages")
QVariantMap leftOutOf(const QString &box)
{
    QFile f(QStandardPaths::writableLocation(QStandardPaths::GenericStateLocation) + QStringLiteral("/zirah/lockers-left-out.json"));
    if (!f.open(QIODevice::ReadOnly)) return {};
    QVariantMap m = QJsonDocument::fromJson(f.read(256 * 1024)).object().value(box).toObject().toVariantMap();
    if (m.value("count").toInt() > 0) m.insert("size", QLocale().formattedDataSize(m.value("bytes").toLongLong(), 0, QLocale::DataSizeSIFormat));
    return m;
}
}

void Boxes::watchDoors()
{
    if (m_doorsWatched) return;
    m_doorsWatched = true;
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.connect(kDoors, kDoorsPath, kDoors, QStringLiteral("Changed"), this, SLOT(doorsNews()));
    bus.connect(kKeyring, kKeyringPath, kKeyring, QStringLiteral("BoxItemsChanged"), this, SLOT(boxKeyringNews(QString)));
}

void Boxes::doorsNews()
{
    if (!m_current.isEmpty() && !m_doors.isEmpty()) lookAtDoors();
}

void Boxes::boxKeyringNews(const QString &box)
{
    if (box == m_current && !m_doors.isEmpty()) lookAtDoors();
}

void Boxes::lookAtDoors()
{
    watchDoors();
    const QString box = m_current;
    if (box.isEmpty()) return;
    const int asked = ++m_doorsAsked;
    QDBusConnection bus = QDBusConnection::sessionBus();
    // What the doors did (the service starts if it isn't running: it keeps the record)
    auto *doors = new QDBusPendingCallWatcher(bus.asyncCall(doorsCall(QStringLiteral("Doors"), {box}), 10000), this);
    auto *items = new QDBusPendingCallWatcher(bus.asyncCall(keyringCall(QStringLiteral("BoxItems"), {box}), 10000), this);
    auto both = std::make_shared<int>(0);
    auto finish = [this, box, asked, doors, items, both] {
        if (++*both < 2) return;
        doors->deleteLater();
        items->deleteLater();
        if (asked != m_doorsAsked || box != m_current) return;
        QDBusPendingReply<QString> d = *doors;
        QVariantMap m = d.isError() ? QVariantMap() : QJsonDocument::fromJson(d.value().toUtf8()).object().toVariantMap();
        QVariantMap keyring = m.value("keyring").toMap();
        const QDBusMessage r = items->reply();
        QVariantList list;
        if (r.type() == QDBusMessage::ReplyMessage) {
            const QDBusArgument arg = r.arguments().value(0).value<QDBusArgument>();
            arg.beginArray();
            while (!arg.atEnd()) {
                QVariantMap one;
                arg >> one;
                list.append(QVariantMap{{"label", one.value("label")}, {"program", one.value("program")}, {"modified", one.value("modified")}});
            }
            arg.endArray();
        }
        keyring.insert("items", list);
        keyring.insert("locked", r.type() == QDBusMessage::ErrorMessage && r.errorName().endsWith(QLatin1String("IsLocked")));
        m.insert("keyring", keyring);
        m.insert("box", box);
        m.insert("known", !d.isError());
        m.insert("leftOut", leftOutOf(box));
        // Which of its AI apps have the Calculator (their settings in its home)
        m.insert("aiApps", aiapps::look(homeOf(box)));
        // …and which of them are there at all (their own folders): only then the page shows the Calculator
        m.insert("aiFound", aiapps::found(homeOf(box)));
        m.insert("browser", browserName());
        m_doors = m;
        emit doorsChanged();
    };
    connect(doors, &QDBusPendingCallWatcher::finished, this, finish);
    connect(items, &QDBusPendingCallWatcher::finished, this, finish);
}

void Boxes::setDoor(const QString &door, bool on)
{
    if (m_current.isEmpty()) return;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(doorsCall(QStringLiteral("SetDoor"), {m_current, door, on}), 10000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w] {
        w->deleteLater();
        if (w->isError()) emit message(tr("The door didn’t change: %1").arg(w->error().message()));
        lookAtDoors();
    });
}

void Boxes::setAiApps(const QVariantMap &ticks)
{
    if (m_current.isEmpty()) return;
    const QString box = m_current;
    const QVariantMap was = aiapps::look(homeOf(box));
    const QStringList problems = aiapps::apply(homeOf(box), ticks);
    QStringList added, taken;
    const QList<QPair<QString, QString>> names{{"claude", tr("Claude")}, {"codex", tr("ChatGPT and Codex")}, {"kiro", tr("Kiro")}};
    for (const auto &[key, name] : names) {
        if (!ticks.contains(key)) continue;
        if (ticks.value(key).toBool()) added << name;
        else if (was.value(key).toBool()) taken << name;
    }
    if (!problems.isEmpty()) emit message(problems.join(u' '));
    else if (!added.isEmpty())
        emit message(tr("The Calculator is set up in %1. Start them again in the box to use it.").arg(QLocale().createSeparatedList(added)));
    else if (!taken.isEmpty())
        emit message(tr("The Calculator is taken out of %1.").arg(QLocale().createSeparatedList(taken)));
    lookAtDoors();
}

void Boxes::emptyKeyring()
{
    if (m_current.isEmpty()) return;
    auto *w = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(keyringCall(QStringLiteral("EmptyBox"), {m_current}), 10000), this);
    const QString box = m_current;
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, w, box] {
        w->deleteLater();
        if (w->isError()) emit message(tr("%1’s keyring wasn’t emptied: %2").arg(box, w->error().message()));
        else emit message(tr("%1’s keyring is empty. Its apps ask you to sign in again.").arg(box));
        lookAtDoors();
    });
}

void Boxes::forgetDoors(const QString &name)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    bus.asyncCall(doorsCall(QStringLiteral("Forget"), {name}), 10000);
    // Its keyring goes with it, its home kept or not: a box made later with the
    // same name (another system, other apps) never finds this one's sign-ins
    bus.asyncCall(keyringCall(QStringLiteral("ForgetBox"), {name}), 10000);
}
}
