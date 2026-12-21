#pragma once
// Zirah Calendar's helpers for QML (singleton "Cal"): time zones (their
// names, offsets at a moment, their clock changes), the app's own settings
// (~/.config/zirah/calendar.json: the view, a second time zone), choosing a
// file through the desktop's file chooser, and opening Control Panel ›
// Accounts. Calendars, events and their changes come from zirah-pim (Pim).
#include <QObject>
#include <QVariantList>
#include <QVariantMap>
#include <QtQml/qqmlregistration.h>

class QQmlEngine;
class QJSEngine;

class CalendarApp : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Cal)
    QML_SINGLETON
    // {view, secondZone}
    Q_PROPERTY(QVariantMap settings READ settings NOTIFY settingsChanged)
    Q_PROPERTY(QString localZone READ localZone CONSTANT)
    Q_PROPERTY(QString localZoneName READ localZoneName CONSTANT)
    // A fixed "now" for pictures (ZIRAH_CALENDAR_NOW, seconds), else 0
    Q_PROPERTY(double demoNow READ demoNow CONSTANT)

  public:
    static CalendarApp *instance();
    static CalendarApp *create(QQmlEngine *, QJSEngine *);

    QVariantMap settings() const { return m_settings; }
    QString localZone() const;
    QString localZoneName() const;
    double demoNow() const { return m_demoNow; }

    Q_INVOKABLE void setSetting(const QString &key, const QVariant &value);
    /** [{id, name, region, offset (seconds now), offsetText ("UTC+1")}], by name; `text` narrows. 300 at most. */
    Q_INVOKABLE QVariantList zones(const QString &text = QString()) const;
    /** The zone's offset from UTC at that moment (seconds), and the computer's own. */
    Q_INVOKABLE int offsetAt(const QString &zone, double secs) const;
    Q_INVOKABLE int localOffsetAt(double secs) const;
    /** "New York" from "America/New_York". */
    Q_INVOKABLE QString cityOf(const QString &zone) const;
    /** The next clock change in the zone after `secs` within a year: {at, before, after} or {}. */
    Q_INVOKABLE QVariantMap nextChange(const QString &zone, double secs) const;
    /** ISO week number of the day at `secs` (local). */
    Q_INVOKABLE int isoWeek(double secs) const;
    /** Seconds since the epoch of local midnight of y-m-d (month 1–12), so the app never trusts JS's own zone. */
    Q_INVOKABLE double dayStart(int y, int m, int d) const;
    /** Local wall time at `secs` as {y, m, d, hh, mm, dow (1 = Monday)}. */
    Q_INVOKABLE QVariantMap parts(double secs) const;
    /** Seconds at local y-m-d hh:mm. */
    Q_INVOKABLE double at(int y, int m, int d, int hh, int mm) const;
    /** Seconds at y-m-d hh:mm on a zone's clock ("" = here). */
    Q_INVOKABLE double atIn(const QString &zone, int y, int m, int d, int hh, int mm) const;
    /** Wall time at `secs` on a zone's clock ("" = here): {y, m, d, hh, mm, dow}. */
    Q_INVOKABLE QVariantMap partsIn(const QString &zone, double secs) const;
    /** Text of a moment in a zone ("" = here), with a Qt date format. */
    Q_INVOKABLE QString format(double secs, const QString &fmt, const QString &zone = QString()) const;

    /** The desktop's file chooser: emits fileChosen(purpose, path). save: a Save dialog with `name`. */
    Q_INVOKABLE void chooseFile(const QString &purpose, const QString &title, bool save = false, const QString &name = QString());
    Q_INVOKABLE void openAccounts() const;
    Q_INVOKABLE void openLink(const QString &url) const;
    Q_INVOKABLE void openContact(const QString &uid) const;

  signals:
    void settingsChanged();
    void fileChosen(const QString &purpose, const QString &path);

  private slots:
    void onPortalResponse(uint response, const QVariantMap &results);

  private:
    explicit CalendarApp(QObject *parent = nullptr);
    void save() const;
    QVariantMap m_settings;
    QString m_choosing;
    double m_demoNow = 0;
};
