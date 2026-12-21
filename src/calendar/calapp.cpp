#include "calapp.h"
#include "language.h"

#include <QCoreApplication>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCall>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJSEngine>
#include <QJsonObject>
#include <QLocale>
#include <QProcess>
#include <QRandomGenerator>
#include <QSaveFile>
#include <QStandardPaths>
#include <QTimeZone>
#include <QUrl>

namespace
{
CalendarApp *s_instance = nullptr;
QString settingsPath()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericConfigLocation) + QStringLiteral("/zirah/calendar.json");
}
QString offsetText(int secs)
{
    if (secs == 0) return QStringLiteral("UTC");
    const int a = qAbs(secs);
    QString t = QStringLiteral("UTC%1%2").arg(secs < 0 ? '-' : '+').arg(a / 3600);
    if (a % 3600) t += QStringLiteral(":%1").arg((a % 3600) / 60, 2, 10, QLatin1Char('0'));
    return t;
}
}

CalendarApp *CalendarApp::instance() { return s_instance ? s_instance : new CalendarApp(qApp); }
CalendarApp *CalendarApp::create(QQmlEngine *, QJSEngine *)
{
    CalendarApp *a = instance();
    QJSEngine::setObjectOwnership(a, QJSEngine::CppOwnership);
    return a;
}

CalendarApp::CalendarApp(QObject *parent) : QObject(parent)
{
    s_instance = this;
    QFile f(settingsPath());
    if (f.open(QIODevice::ReadOnly)) m_settings = QJsonDocument::fromJson(f.read(64 * 1024)).object().toVariantMap();
    if (!m_settings.contains("view")) m_settings["view"] = QStringLiteral("week");
    m_demoNow = qEnvironmentVariable("ZIRAH_CALENDAR_NOW").toDouble();
}

void CalendarApp::save() const
{
    QDir().mkpath(QFileInfo(settingsPath()).path());
    QSaveFile f(settingsPath());
    if (!f.open(QIODevice::WriteOnly)) return;
    f.write(QJsonDocument(QJsonObject::fromVariantMap(m_settings)).toJson());
    f.commit();
}

void CalendarApp::setSetting(const QString &key, const QVariant &value)
{
    static const QStringList allowed{"view", "secondZone"};
    if (!allowed.contains(key) || m_settings.value(key) == value) return;
    m_settings[key] = value;
    save();
    emit settingsChanged();
}

QString CalendarApp::localZone() const { return QString::fromUtf8(QTimeZone::systemTimeZoneId()); }
QString CalendarApp::localZoneName() const { return cityOf(localZone()); }

QString CalendarApp::cityOf(const QString &zone) const
{
    if (zone.isEmpty()) return {};
    if (zone == "UTC" || zone == "Etc/UTC") return QStringLiteral("UTC");
    QString c = zone.section('/', -1);
    c.replace('_', ' ');
    return c;
}

QVariantList CalendarApp::zones(const QString &text) const
{
    const QString t = text.trimmed().toLower();
    const qint64 now = QDateTime::currentSecsSinceEpoch();
    QVariantList out;
    for (const QByteArray &id : QTimeZone::availableTimeZoneIds()) {
        const QString zone = QString::fromUtf8(id);
        if (!zone.contains('/') || zone.startsWith("Etc/") || zone.startsWith("SystemV/") || zone.startsWith("US/")) continue;
        const QString city = cityOf(zone);
        if (!t.isEmpty() && !city.toLower().contains(t) && !zone.toLower().contains(t)) continue;
        const QTimeZone z(id);
        const int off = z.offsetFromUtc(QDateTime::fromSecsSinceEpoch(now));
        out << QVariantMap{{"id", zone}, {"name", city}, {"region", zone.section('/', 0, 0)}, {"offset", off}, {"offsetText", offsetText(off)}};
        if (out.size() >= 300) break;
    }
    std::sort(out.begin(), out.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value("name").toString().localeAwareCompare(b.toMap().value("name").toString()) < 0;
    });
    return out;
}

int CalendarApp::offsetAt(const QString &zone, double secs) const
{
    const QTimeZone z(zone.toUtf8());
    if (!z.isValid()) return localOffsetAt(secs);
    return z.offsetFromUtc(QDateTime::fromSecsSinceEpoch(qint64(secs)));
}

int CalendarApp::localOffsetAt(double secs) const
{
    return QDateTime::fromSecsSinceEpoch(qint64(secs)).offsetFromUtc();
}

QVariantMap CalendarApp::nextChange(const QString &zone, double secs) const
{
    const QTimeZone z(zone.toUtf8());
    if (!z.isValid() || !z.hasTransitions()) return {};
    const QTimeZone::OffsetData d = z.nextTransition(QDateTime::fromSecsSinceEpoch(qint64(secs)));
    if (!d.atUtc.isValid() || d.atUtc.toSecsSinceEpoch() > qint64(secs) + 366LL * 86400) return {};
    return {{"at", double(d.atUtc.toSecsSinceEpoch())}, {"after", d.offsetFromUtc}, {"before", z.offsetFromUtc(d.atUtc.addSecs(-1))}};
}

int CalendarApp::isoWeek(double secs) const
{
    return QDateTime::fromSecsSinceEpoch(qint64(secs)).date().weekNumber();
}

double CalendarApp::dayStart(int y, int m, int d) const
{
    return double(QDate(y, m, d).startOfDay().toSecsSinceEpoch());
}

QVariantMap CalendarApp::parts(double secs) const
{
    const QDateTime t = QDateTime::fromSecsSinceEpoch(qint64(secs));
    return {{"y", t.date().year()}, {"m", t.date().month()}, {"d", t.date().day()}, {"hh", t.time().hour()}, {"mm", t.time().minute()},
            {"dow", t.date().dayOfWeek()}};
}

double CalendarApp::at(int y, int m, int d, int hh, int mm) const
{
    return double(QDateTime(QDate(y, m, d), QTime(qBound(0, hh, 23), qBound(0, mm, 59))).toSecsSinceEpoch());
}

double CalendarApp::atIn(const QString &zone, int y, int m, int d, int hh, int mm) const
{
    const QTimeZone z(zone.toUtf8());
    if (zone.isEmpty() || !z.isValid()) return at(y, m, d, hh, mm);
    return double(QDateTime(QDate(y, m, d), QTime(qBound(0, hh, 23), qBound(0, mm, 59)), z).toSecsSinceEpoch());
}

QVariantMap CalendarApp::partsIn(const QString &zone, double secs) const
{
    QDateTime t = QDateTime::fromSecsSinceEpoch(qint64(secs));
    const QTimeZone z(zone.toUtf8());
    if (!zone.isEmpty() && z.isValid()) t = t.toTimeZone(z);
    return {{"y", t.date().year()}, {"m", t.date().month()}, {"d", t.date().day()}, {"hh", t.time().hour()}, {"mm", t.time().minute()},
            {"dow", t.date().dayOfWeek()}};
}

QString CalendarApp::format(double secs, const QString &fmt, const QString &zone) const
{
    QDateTime t = QDateTime::fromSecsSinceEpoch(qint64(secs));
    if (!zone.isEmpty()) {
        const QTimeZone z(zone.toUtf8());
        if (z.isValid()) t = t.toTimeZone(z);
    }
    return zirah::language::date(t, fmt);   // the person's day and month names and digits
}

void CalendarApp::chooseFile(const QString &purpose, const QString &title, bool save, const QString &name)
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.isConnected()) return;
    const QString token = QStringLiteral("zirahcalendar%1").arg(QRandomGenerator::global()->bounded(1000000));
    QString sender = bus.baseService().mid(1).replace(QLatin1Char('.'), QLatin1Char('_'));
    const QString path = QStringLiteral("/org/freedesktop/portal/desktop/request/%1/%2").arg(sender, token);
    bus.connect(QStringLiteral("org.freedesktop.portal.Desktop"), path, QStringLiteral("org.freedesktop.portal.Request"), QStringLiteral("Response"),
                this, SLOT(onPortalResponse(uint, QVariantMap)));
    m_choosing = purpose;
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.freedesktop.portal.Desktop"), QStringLiteral("/org/freedesktop/portal/desktop"),
                                                    QStringLiteral("org.freedesktop.portal.FileChooser"), save ? QStringLiteral("SaveFile") : QStringLiteral("OpenFile"));
    QVariantMap options{{QStringLiteral("handle_token"), token}, {QStringLiteral("modal"), true}};
    if (save && !name.isEmpty()) options.insert(QStringLiteral("current_name"), name);
    m << QString() << title << options;
    bus.asyncCall(m);
}

void CalendarApp::onPortalResponse(uint response, const QVariantMap &results)
{
    const QString purpose = m_choosing;
    m_choosing.clear();
    if (response != 0) return;
    const QStringList uris = results.value(QStringLiteral("uris")).toStringList();
    if (!uris.isEmpty()) emit fileChosen(purpose, QUrl(uris.first()).toLocalFile());
}

void CalendarApp::openAccounts() const
{
    QProcess::startDetached(QStringLiteral("zirah-control-panel"), {QStringLiteral("--page"), QStringLiteral("accounts")});
}

void CalendarApp::openLink(const QString &url) const
{
    const QUrl u(url);
    if (u.scheme() != "https" && u.scheme() != "http") return;
    QProcess::startDetached(QStringLiteral("xdg-open"), {u.toString()});
}

void CalendarApp::openContact(const QString &uid) const
{
    if (uid.isEmpty()) return;
    QProcess::startDetached(QStringLiteral("zirah-contacts"), {QStringLiteral("--card"), uid});
}
