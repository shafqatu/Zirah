#pragma once
// Control Panel › Language & Region: your languages in order and the formats
// you read dates, numbers and money in (the shell keeps them, shell.json
// "prefs", and hands them to apps), shown as real samples; the time zone and
// setting the time by itself (systemd's timedated, which asks for an
// administrator's password for the zone); finding a time zone by city.
//
// A language or region this computer hasn't got yet is made first
// (zirah-settings-helper locale, which runs locale-gen).
#include <QObject>
#include <QQmlEngine>
#include <QVariantList>
#include <QVariantMap>

class Region : public QObject
{
    Q_OBJECT
    QML_NAMED_ELEMENT(Region)
    QML_SINGLETON
    // [{code: "en_GB", name: "English (UK)", hello: "Hello", spelling: false}], in order
    // (spelling: for spelling only, 0.9.7: Zirah isn't in it, its pack is the word list alone)
    Q_PROPERTY(QVariantList languages READ languages NOTIFY changed)
    Q_PROPERTY(QString formats READ formats NOTIFY changed)              // "en_GB"
    Q_PROPERTY(QString formatsName READ formatsName NOTIFY changed)      // "United Kingdom"
    // {date, dateWords, shortDate, time, number, money, currency, weekStart, measures}
    Q_PROPERTY(QVariantMap samples READ samples NOTIFY changed)
    // {zone, city, country, abbreviation, offset, x, y, ntp, canNtp}
    Q_PROPERTY(QVariantMap clock READ clock NOTIFY changed)
    Q_PROPERTY(bool busy READ busy NOTIFY changed)
    // The first language of this session (LANGUAGE, else LANG): "ur_PK". A
    // language chosen now is spoken from the next sign-in (signOut())
    Q_PROPERTY(QString sessionLanguage READ sessionLanguage CONSTANT)
    Q_PROPERTY(QString error READ error NOTIFY changed)

public:
    explicit Region(QObject *parent = nullptr);
    QVariantList languages() const;
    QString formats() const;
    QString formatsName() const;
    QVariantMap samples() const;
    QVariantMap clock() const;
    bool busy() const { return m_busy; }
    QString error() const { return m_error; }

    /** Languages to add: [{value: "de_DE", label: "Deutsch (Deutschland)", sub: "German"}] */
    Q_INVOKABLE QVariantList languageChoices() const;
    /** Regions for the formats: [{value: "en_GB", label: "United Kingdom", sub: "English"}] */
    Q_INVOKABLE QVariantList regionChoices() const;
    Q_INVOKABLE void setLanguages(const QStringList &codes);
    Q_INVOKABLE void setFormats(const QString &code);
    /** Time zones whose city or country starts with what's typed:
        [{zone, city, country, abbreviation, time, day, x, y, tomorrow, yesterday}] */
    Q_INVOKABLE QVariantList findZones(const QString &text) const;
    Q_INVOKABLE void setTimeZone(const QString &zone);
    Q_INVOKABLE void setNtp(bool on);
    Q_INVOKABLE void refresh();
    /** Sign out, as the power menu asks it (apps with unsaved work ask first). */
    Q_INVOKABLE void signOut();
    QString sessionLanguage() const;

signals:
    void changed();
    void zoneDone(bool ok, const QString &why);

private:
    struct Zone { QString zone, city, country, countryCode; double lat = 0, lon = 0; };
    void loadZones() const;
    QVariantMap zoneMap(const Zone &z) const;
    QStringList prefLanguages() const;
    // Make a locale (pkexec helper) if needed, then run `then`
    void ensureLocale(const QString &code, std::function<void()> then);
    static bool haveLocale(const QString &code);
    mutable QList<Zone> m_zones;
    QString m_zone;
    bool m_ntp = false, m_canNtp = false, m_busy = false;
    QString m_error;
};
