#include "widgetfeed.h"

#include <QCoreApplication>
#include <QJsonArray>

WidgetFeed *WidgetFeed::instance()
{
    static WidgetFeed *feed = [] {
        auto *f = new WidgetFeed(QCoreApplication::instance());
        QJSEngine::setObjectOwnership(f, QJSEngine::CppOwnership);
        return f;
    }();
    return feed;
}

WidgetFeed *WidgetFeed::create(QQmlEngine *, QJSEngine *) { return instance(); }

bool WidgetFeed::may(const char *read) const { return m_allowed.contains(QLatin1StringView(read)); }

void WidgetFeed::setBattery(const QVariantMap &battery)
{
    if (battery == m_battery) return;
    m_battery = battery;
    emit changed();
}

void WidgetFeed::setComputer(const QVariantMap &computer)
{
    if (computer == m_computer) return;
    m_computer = computer;
    emit changed();
}

void WidgetFeed::setWeather(const QVariantMap &weather)
{
    if (weather == m_weather) return;
    m_weather = weather;
    emit changed();
}

void WidgetFeed::setCalendar(const QVariantList &calendar)
{
    if (calendar == m_calendar) return;
    m_calendar = calendar;
    emit changed();
}

void WidgetFeed::setLook(const QVariantMap &look)
{
    if (look == m_look) return;
    m_look = look;
    emit lookChanged();
}

void WidgetFeed::setAllowed(const QStringList &reads)
{
    if (reads == m_allowed) return;
    m_allowed = reads;
    emit allowedChanged();
}

void WidgetFeed::setOnline(const QStringList &hosts)
{
    if (hosts == m_online) return;
    m_online = hosts;
    emit allowedChanged();
}

void WidgetFeed::setKey(const QString &state, const QString &host)
{
    if (state == m_keyState && host == m_keyHost) return;
    m_keyState = state;
    m_keyHost = host;
    emit keyChanged();
}

bool WidgetFeed::setFromJson(const QJsonObject &line)
{
    const QString t = line.value(QLatin1StringView("t")).toString();
    if (t == QLatin1StringView("look")) {
        const QJsonValue look = line.value(QLatin1StringView("look"));
        if (look.isObject()) {
            setLook(look.toObject().toVariantMap());
        } else {
            QJsonObject rest = line;      // the look's fields on the line itself
            rest.remove(QLatin1StringView("t"));
            setLook(rest.toVariantMap());
        }
        return true;
    }
    if (t != QLatin1StringView("feed")) return false;
    // One snapshot (what isn't in it is empty again): all four, then one changed()
    bool any = false;
    auto map = [&](const char *key, QVariantMap &into) {
        const QVariantMap v = may(key) ? line.value(QLatin1StringView(key)).toObject().toVariantMap() : QVariantMap();
        if (v != into) { into = v; any = true; }
    };
    map("battery", m_battery);
    map("computer", m_computer);
    map("weather", m_weather);
    const QVariantList cal = may("calendar") ? line.value(QLatin1StringView("calendar")).toArray().toVariantList() : QVariantList();
    if (cal != m_calendar) { m_calendar = cal; any = true; }
    if (any) emit changed();
    return true;
}
