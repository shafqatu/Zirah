#pragma once
// Zirah Clocks, the window's helpers: the agent's link ("Clocks"), and
// "ClocksApp" for what QML can't do by itself: other time zones, the offline
// places list (src/common/places.h, shared with Zirah Weather), Weather's
// own places, songs in Music for an alarm, the clipboard, and "Test waking"
// (asked of the root wake helper directly; the app isn't sealed, the agent is).
#include <QJsonObject>
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

#include "clocksclient.h"

class QJSEngine;
class QQmlEngine;

class ClocksLink : public ClocksClient
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Clocks)
    QML_SINGLETON
  public:
    static ClocksLink *create(QQmlEngine *, QJSEngine *);
    static ClocksLink *instance();
  private:
    // Private: QML makes a singleton with a public default constructor itself;
    // this way it asks create(), which knows about the sample
    explicit ClocksLink(QObject *parent = nullptr) : ClocksClient(parent) {}
};

class ClocksApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(ClocksApp)
    QML_SINGLETON
    // Pictures with made-up alarms, places and times (zirah-clocks --demo)
    Q_PROPERTY(bool sample READ sample CONSTANT)
    Q_PROPERTY(double sampleNow READ sampleNow CONSTANT)
    Q_PROPERTY(QString zone READ zone NOTIFY zoneChanged)            // "Europe/Oslo"
    Q_PROPERTY(QVariantMap here READ here NOTIFY zoneChanged)        // {name, lat, lon, tz}: Weather's "here", else the zone's city
    Q_PROPERTY(bool testing READ testing NOTIFY testingChanged)
    Q_PROPERTY(QVariantMap lastTest READ lastTest NOTIFY testingChanged)
    Q_PROPERTY(bool placesAvailable READ placesAvailable CONSTANT)
    Q_PROPERTY(bool hasBattery READ hasBattery CONSTANT)

  public:
    static ClocksApp *create(QQmlEngine *, QJSEngine *);
    static ClocksApp *instance();

    bool sample() const { return m_sample; }
    double sampleNow() const;
    QString zone() const;
    QVariantMap here() const;
    bool testing() const { return m_testing; }
    QVariantMap lastTest() const { return m_lastTest; }
    bool placesAvailable() const;
    bool hasBattery() const;

    /** In time zone `tz` at `ms`: {hour, minute, second, hm "21:35", offset (s), rel (s from here),
     *  dayDiff (-1, 0, 1 from here), weekday (1 Mon…7), abbrev, dateText}. */
    Q_INVOKABLE QVariantMap zoneAt(const QString &tz, double ms) const;
    /** The hour (0–23) in `tz` for each of the 24 hours from local midnight of `dayMs`. */
    Q_INVOKABLE QVariantList hoursIn(const QString &tz, double dayMs) const;
    Q_INVOKABLE QVariantList searchPlaces(const QString &text, int limit = 8) const;
    Q_INVOKABLE QVariantList weatherPlaces() const;
    /** Songs in ~/Music (and Music/Ringtones) an alarm can play: [{path, name}] */
    Q_INVOKABLE QVariantList songs() const;
    Q_INVOKABLE void copy(const QString &text) const;
    Q_INVOKABLE void testWaking();
    Q_INVOKABLE void openCalendar(double ms) const;
    Q_INVOKABLE void openJobs() const;
    /** The sample's state, for pictures */
    Q_INVOKABLE QVariantMap sampleState() const;

  signals:
    void zoneChanged();
    void testingChanged();
    void tested(const QVariantMap &result);

  private:
    explicit ClocksApp(QObject *parent = nullptr);   // one, through instance() (see ClocksLink)
    bool m_sample = false;
    bool m_testing = false;
    QVariantMap m_lastTest;
};
