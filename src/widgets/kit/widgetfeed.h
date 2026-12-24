#pragma once
// What feeds the Widgets kit (src/widgets/CONTRACT.md, "What feeds the kit"):
// Battery, Computer, Weather, Events and Look read WidgetFeed. In the host,
// Zirah's own code fills it (Feeds, src/widgets/host/zirah); in
// zirah-widget-walled, the host's "feed" and "look" lines do, with only what
// was agreed.
//
// It is also the hook that tells a program what a widget's BarItem and
// QuickTile show (barItem/tile signals), and how a click on the bar reaches
// them (pickRow, clickTile).
//
// The setters are C++ only: a widget's QML reads the feed, it never writes it.
#include <QJsonObject>
#include <QObject>
#include <QQmlEngine>
#include <QStringList>
#include <QVariantList>
#include <QVariantMap>

class WidgetFeed : public QObject
{
    Q_OBJECT
    QML_ELEMENT
    QML_SINGLETON
    // { present, percent, charging }
    Q_PROPERTY(QVariantMap battery READ battery NOTIFY changed)
    // { cpu, cpuHistory, memoryUsed, memoryTotal }
    Q_PROPERTY(QVariantMap computer READ computer NOTIFY changed)
    // { place, now, sky, high, low, glyph, hours: [{ hour, temp, glyph }] }
    Q_PROPERTY(QVariantList calendar READ calendar NOTIFY changed)
    Q_PROPERTY(QVariantMap weather READ weather NOTIFY changed)
    // { name, dark, night, level, accent, textScale, uiFont, monoFont, rtl, lang }
    Q_PROPERTY(QVariantMap look READ look NOTIFY lookChanged)
    // The reads allowed (battery, computer, weather, calendar) and the hosts a
    // widget may reach (Fetch refuses the rest itself; the walled program's
    // network refuses them too)
    Q_PROPERTY(QStringList allowed READ allowed NOTIFY allowedChanged)
    Q_PROPERTY(QStringList online READ online NOTIFY allowedChanged)
    // A widget with a key (0.9.7): "" while it's there, "missing" when the
    // person hasn't given one yet, "refused" when its site said no; keyHost
    // is the site. Widget shows its "Needs your key" face then
    Q_PROPERTY(QString keyState READ keyState NOTIFY keyChanged)
    Q_PROPERTY(QString keyHost READ keyHost NOTIFY keyChanged)

public:
    static WidgetFeed *instance();
    static WidgetFeed *create(QQmlEngine *, QJSEngine *);

    QVariantMap battery() const { return m_battery; }
    QVariantMap computer() const { return m_computer; }
    QVariantMap weather() const { return m_weather; }
    QVariantList calendar() const { return m_calendar; }
    QVariantMap look() const { return m_look; }
    QStringList allowed() const { return m_allowed; }
    QStringList online() const { return m_online; }
    QString keyState() const { return m_keyState; }
    QString keyHost() const { return m_keyHost; }

    void setBattery(const QVariantMap &battery);
    void setComputer(const QVariantMap &computer);
    void setWeather(const QVariantMap &weather);
    void setCalendar(const QVariantList &calendar);
    void setLook(const QVariantMap &look);
    void setAllowed(const QStringList &reads);
    void setOnline(const QStringList &hosts);
    void setKey(const QString &state, const QString &host);

    // A line from the host: {"t":"feed", …} (a full snapshot of the agreed
    // reads: what isn't in it is empty again) or {"t":"look","look":{…}}.
    // Reads that weren't allowed are dropped. False: not one of those.
    bool setFromJson(const QJsonObject &line);

    // BarItem and QuickTile report here (src/widgets/kit/BarItem.qml)
    Q_INVOKABLE void reportItem(const QVariantMap &item) { emit barItem(item); }
    Q_INVOKABLE void reportItemGone() { emit barItemGone(); }
    Q_INVOKABLE void reportTile(const QVariantMap &tile) { emit this->tile(tile); }
    Q_INVOKABLE void reportTileGone() { emit tileGone(); }

public slots:
    // A row of the item's menu was clicked: BarItem's picked(name)
    void pickRow(const QString &row) { emit rowPicked(row); }
    // The tile was clicked: QuickTile's clicked()
    void clickTile() { emit tileClicked(); }
    // The face's "Add key…": the host shows its own key card (only it asks for a key)
    void askKey() { if (!m_keyState.isEmpty()) emit keyAsked(); }

signals:
    void changed();          // battery, computer, weather or calendar
    void lookChanged();
    void allowedChanged();
    void keyChanged();
    void keyAsked();
    // What a widget's BarItem shows: { symbol, text, head, sub, rows: [{ name, label, symbol, radio, check, on } | { line: true }] }
    void barItem(const QVariantMap &item);
    void barItemGone();
    // What its QuickTile shows: { symbol, text, sub, on }
    void tile(const QVariantMap &tile);
    void tileGone();
    // Towards the widget
    void rowPicked(const QString &row);
    void tileClicked();

private:
    explicit WidgetFeed(QObject *parent = nullptr) : QObject(parent) {}
    bool may(const char *read) const;

    QVariantMap m_battery, m_computer, m_weather, m_look;
    QVariantList m_calendar;
    QStringList m_allowed, m_online;
    QString m_keyState, m_keyHost;
};
