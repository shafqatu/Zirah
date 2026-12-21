#pragma once
// Zirah's offline places list: about 70,000 towns of 5,000 people or more
// (GeoNames cities5000, CC BY 4.0), kept on the computer in
// /usr/share/zirah/places/places.bin (scripts/build-places.sh, the
// zirah-places package). Searched here; nothing is ever looked up online and
// no place is guessed from the internet address. Used by Zirah Weather
// ("Add a place") and Zirah Clocks (world clocks).
//
// A place is a map: {id (GeoNames id; 0 for typed coordinates), name, admin1
// (the region, may be ""), country (its English name), cc (ISO 3166 code),
// lat, lon (degrees), elev (metres; missing when not known), tz (IANA time
// zone), pop (people)}. Typed coordinates add {typed: true, near: the nearest
// town's name}.
//
// ZIRAH_PLACES_FILE points somewhere else (tests). Read-only and safe to
// share between threads once made.
#include <QByteArray>
#include <QFile>
#include <QObject>
#include <QString>
#include <QVariantList>
#include <QVariantMap>

namespace zirah
{
class Places : public QObject
{
    Q_OBJECT
    Q_PROPERTY(bool available READ available CONSTANT)
    Q_PROPERTY(int count READ count CONSTANT)
    Q_PROPERTY(QString dataDate READ dataDate CONSTANT)   // when GeoNames' files were taken, "2026-12-06"

  public:
    explicit Places(QObject *parent = nullptr);
    ~Places() override;

    /** The list shared in this process (made on first use). */
    static Places *shared();

    bool available() const { return m_count > 0; }
    int count() const { return int(m_count); }
    QString dataDate() const;

    /** Towns whose name (or another name) starts with TEXT, best first: whole
     *  names, then starts of names, then starts of later words; more people
     *  first within each. "Paris, us" or "Paris, Texas" narrows by country
     *  code, country or region. */
    Q_INVOKABLE QVariantList search(const QString &text, int limit = 8) const;
    /** The town with this GeoNames id; {} when not in the list. */
    Q_INVOKABLE QVariantMap byId(int id) const;
    /** The nearest town of the list (by great-circle distance); {} without the list. */
    Q_INVOKABLE QVariantMap nearest(double lat, double lon) const;
    /** Typed coordinates ("59.91, 10.75", "59.91 N 10.75 E", "59°54′N 10°45′E",
     *  "-33.87 151.21"): a place with id 0, named by its coordinates, the nearest
     *  town's time zone and name (near); {} when TEXT isn't coordinates. */
    Q_INVOKABLE QVariantMap typed(const QString &text) const;
    /** A place from coordinates (as typed(), from numbers). */
    Q_INVOKABLE QVariantMap atCoordinates(double lat, double lon) const;
    /** Kilometres between two points. */
    Q_INVOKABLE static double distanceKm(double lat1, double lon1, double lat2, double lon2);
    /** "Norway" for "NO" (English, from Qt's list). */
    Q_INVOKABLE static QString countryName(const QString &cc);
    /** Lower case without accents, as the list's search names are. */
    static QString fold(const QString &s);

  private:
    struct Rec;
    const Rec *rec(quint32 i) const;
    const char *str(quint32 off) const;
    QVariantMap toMap(quint32 i) const;
    bool open(const QString &path);

    QFile m_file;
    const uchar *m_data = nullptr;
    qint64 m_size = 0;
    quint32 m_count = 0, m_tzCount = 0, m_a1Count = 0;
    quint32 m_records = 0, m_tz = 0, m_a1 = 0, m_strings = 0, m_stringsSize = 0, m_date = 0;
};
}
