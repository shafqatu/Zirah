#include "places.h"

#include <QHash>
#include <QLocale>
#include <QRegularExpression>
#include <QtEndian>

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

namespace zirah
{
namespace
{
constexpr int kHeader = 64;
constexpr int kRecSize = 28;
constexpr double kPi = 3.14159265358979323846;

quint32 u32(const uchar *p) { return qFromLittleEndian<quint32>(p); }
}

struct Places::Rec
{
    uchar b[kRecSize];
    quint32 id() const { return u32(b); }
    double lat() const { return qint32(u32(b + 4)) / 1e5; }
    double lon() const { return qint32(u32(b + 8)) / 1e5; }
    quint32 pop() const { return u32(b + 12); }
    int elev() const { return qFromLittleEndian<qint16>(b + 16); }
    quint16 tz() const { return qFromLittleEndian<quint16>(b + 18) & 0x7fff; }
    bool capital() const { return qFromLittleEndian<quint16>(b + 18) & 0x8000; }
    quint16 a1() const { return qFromLittleEndian<quint16>(b + 20); }
    QString cc() const { return QString::fromLatin1(reinterpret_cast<const char *>(b + 22), 2); }
    quint32 name() const { return u32(b + 24); }
};

Places::Places(QObject *parent) : QObject(parent)
{
    const QString path = qEnvironmentVariableIsSet("ZIRAH_PLACES_FILE") ? qEnvironmentVariable("ZIRAH_PLACES_FILE")
                                                                         : QStringLiteral("/usr/share/zirah/places/places.bin");
    if (!open(path)) {
        m_count = 0;
        m_data = nullptr;
    }
}

Places::~Places()
{
    if (m_data) m_file.unmap(const_cast<uchar *>(m_data));
}

Places *Places::shared()
{
    static Places *p = new Places;
    return p;
}

bool Places::open(const QString &path)
{
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly)) return false;
    m_size = m_file.size();
    if (m_size < kHeader || m_size > (64 << 20)) return false;
    m_data = m_file.map(0, m_size);
    if (!m_data || std::memcmp(m_data, "FXPLACE1", 8) != 0) return false;
    const uchar *h = m_data + 8;
    m_count = u32(h);
    m_tzCount = u32(h + 4);
    m_a1Count = u32(h + 8);
    m_records = u32(h + 12);
    m_tz = u32(h + 16);
    m_a1 = u32(h + 20);
    m_strings = u32(h + 24);
    m_stringsSize = u32(h + 28);
    m_date = u32(h + 32);
    auto fits = [this](quint64 off, quint64 len) { return off <= quint64(m_size) && len <= quint64(m_size) - off; };
    if (!fits(m_records, quint64(m_count) * kRecSize) || !fits(m_tz, quint64(m_tzCount) * 4) || !fits(m_a1, quint64(m_a1Count) * 4)
        || !fits(m_strings, m_stringsSize) || m_stringsSize == 0 || m_data[m_strings + m_stringsSize - 1] != 0)
        return false;
    return true;
}

QString Places::dataDate() const
{
    if (!m_date) return {};
    return QStringLiteral("%1-%2-%3").arg(m_date / 10000).arg((m_date / 100) % 100, 2, 10, QLatin1Char('0')).arg(m_date % 100, 2, 10, QLatin1Char('0'));
}

const Places::Rec *Places::rec(quint32 i) const
{
    return reinterpret_cast<const Rec *>(m_data + m_records + quint64(i) * kRecSize);
}

const char *Places::str(quint32 off) const
{
    if (off >= m_stringsSize) return "";
    return reinterpret_cast<const char *>(m_data + m_strings + off);
}

QString Places::countryName(const QString &cc)
{
    static QHash<QString, QString> cache;
    const QString code = cc.toUpper();
    auto it = cache.constFind(code);
    if (it != cache.constEnd()) return *it;
    const QLocale::Territory t = QLocale::codeToTerritory(code);
    QString name = t == QLocale::AnyTerritory ? code : QLocale::territoryToString(t);
    // Qt's names for a few are catalogue-style
    static const QHash<QString, QString> plainer{{"CD", "DR Congo"}, {"CG", "Congo"}, {"HK", "Hong Kong"}, {"MO", "Macao"},
                                                 {"PS", "Palestine"}, {"KR", "South Korea"}, {"KP", "North Korea"}, {"MM", "Myanmar"}};
    name = plainer.value(code, name);
    cache.insert(code, name);
    return name;
}

QString Places::fold(const QString &s)
{
    QString n = s.normalized(QString::NormalizationForm_KD);
    QString out;
    out.reserve(n.size());
    for (const QChar c : std::as_const(n))
        if (c.category() != QChar::Mark_NonSpacing) out.append(c);
    out = out.toCaseFolded().trimmed();
    out.replace(QStringLiteral("ß"), QStringLiteral("ss"));
    return out;
}

QVariantMap Places::toMap(quint32 i) const
{
    const Rec *r = rec(i);
    QVariantMap m;
    m.insert("id", int(r->id()));
    m.insert("name", QString::fromUtf8(str(r->name())));
    m.insert("admin1", r->a1() < m_a1Count ? QString::fromUtf8(str(u32(m_data + m_a1 + r->a1() * 4))) : QString());
    m.insert("cc", r->cc());
    m.insert("country", countryName(r->cc()));
    m.insert("lat", r->lat());
    m.insert("lon", r->lon());
    if (r->elev() != -32768) m.insert("elev", r->elev());
    m.insert("tz", r->tz() < m_tzCount ? QString::fromUtf8(str(u32(m_data + m_tz + r->tz() * 4))) : QString());
    m.insert("pop", double(r->pop()));
    if (r->capital()) m.insert("capital", true);
    return m;
}

QVariantMap Places::byId(int id) const
{
    if (id <= 0) return {};
    for (quint32 i = 0; i < m_count; ++i)
        if (rec(i)->id() == quint32(id)) return toMap(i);
    return {};
}

double Places::distanceKm(double lat1, double lon1, double lat2, double lon2)
{
    const double r = kPi / 180;
    const double dLat = (lat2 - lat1) * r, dLon = (lon2 - lon1) * r;
    const double a = std::sin(dLat / 2) * std::sin(dLat / 2) + std::cos(lat1 * r) * std::cos(lat2 * r) * std::sin(dLon / 2) * std::sin(dLon / 2);
    return 6371.0 * 2 * std::atan2(std::sqrt(a), std::sqrt(1 - a));
}

QVariantMap Places::nearest(double lat, double lon) const
{
    if (!m_count) return {};
    // The nearest; then, of the towns hardly farther (a part of a city is
    // often nearer than the city itself), the one with the most people
    const double c = std::cos(lat * kPi / 180);
    auto dist2 = [&](const Rec *r) {
        double dLon = std::fabs(r->lon() - lon);
        if (dLon > 180) dLon = 360 - dLon;
        const double dLat = r->lat() - lat, x = dLon * c;
        return dLat * dLat + x * x;
    };
    quint32 best = 0;
    double bestD = 1e18;
    for (quint32 i = 0; i < m_count; ++i)
        if (const double d = dist2(rec(i)); d < bestD) { bestD = d; best = i; }
    const double km = distanceKm(lat, lon, rec(best)->lat(), rec(best)->lon());
    const double reach = km * 1.5 + 8;
    for (quint32 i = 0; i < best; ++i)   // more people come first in the list
        if (distanceKm(lat, lon, rec(i)->lat(), rec(i)->lon()) <= reach && dist2(rec(i)) < bestD * 4 + 0.02) { best = i; break; }
    QVariantMap m = toMap(best);
    m.insert("km", distanceKm(lat, lon, rec(best)->lat(), rec(best)->lon()));
    return m;
}

QVariantMap Places::atCoordinates(double lat, double lon) const
{
    if (!(std::isfinite(lat) && std::isfinite(lon)) || std::fabs(lat) > 90 || std::fabs(lon) > 180) return {};
    auto deg = [](double v, QChar pos, QChar neg) {
        return QStringLiteral("%1° %2").arg(QString::number(std::fabs(v), 'f', 2)).arg(v < 0 ? neg : pos);
    };
    QVariantMap m;
    m.insert("id", 0);
    m.insert("typed", true);
    m.insert("name", deg(lat, u'N', u'S') + QStringLiteral(", ") + deg(lon, u'E', u'W'));
    m.insert("lat", std::round(lat * 1e4) / 1e4);
    m.insert("lon", std::round(lon * 1e4) / 1e4);
    const QVariantMap near = nearest(lat, lon);
    if (!near.isEmpty()) {
        m.insert("near", near.value("name"));
        m.insert("nearKm", near.value("km"));
        m.insert("tz", near.value("tz"));
        m.insert("cc", near.value("cc"));
        m.insert("country", near.value("country"));
        m.insert("admin1", near.value("admin1"));
    } else {
        m.insert("tz", QString());
        m.insert("cc", QString());
        m.insert("country", QString());
        m.insert("admin1", QString());
    }
    return m;
}

QVariantMap Places::typed(const QString &text) const
{
    QString s = text.trimmed();
    s.replace(u'′', u'\'').replace(u'’', u'\'').replace(u'″', u'"').replace(u'−', u'-').replace(u'º', u'°');
    // 59.91, 10.75 · 59.91 N 10.75 E · -33.87 151.21 · 59.91°N; 10.75°E
    static const QRegularExpression dec(QStringLiteral("^([+-]?\\d{1,2}(?:\\.\\d+)?)\\s*°?\\s*([NSns])?\\s*[,;\\s]\\s*([+-]?\\d{1,3}(?:\\.\\d+)?)\\s*°?\\s*([EWOewo])?$"));
    // 59°54'N 10°45'E (seconds may follow)
    static const QRegularExpression dms(QStringLiteral("^(\\d{1,2})\\s*°\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*'\\s*)?(?:(\\d{1,2}(?:\\.\\d+)?)\\s*\"\\s*)?([NSns])\\s*[,;]?\\s*"
                                                       "(\\d{1,3})\\s*°\\s*(?:(\\d{1,2}(?:\\.\\d+)?)\\s*'\\s*)?(?:(\\d{1,2}(?:\\.\\d+)?)\\s*\"\\s*)?([EWOewo])$"));
    double lat = 0, lon = 0;
    if (const auto m = dec.match(s); m.hasMatch()) {
        lat = m.captured(1).toDouble();
        lon = m.captured(3).toDouble();
        if (m.captured(2).compare(QLatin1String("S"), Qt::CaseInsensitive) == 0) lat = -std::fabs(lat);
        if (m.captured(4).compare(QLatin1String("W"), Qt::CaseInsensitive) == 0) lon = -std::fabs(lon);
    } else if (const auto m = dms.match(s); m.hasMatch()) {
        lat = m.captured(1).toDouble() + m.captured(2).toDouble() / 60 + m.captured(3).toDouble() / 3600;
        lon = m.captured(5).toDouble() + m.captured(6).toDouble() / 60 + m.captured(7).toDouble() / 3600;
        if (m.captured(4).compare(QLatin1String("S"), Qt::CaseInsensitive) == 0) lat = -lat;
        if (m.captured(8).compare(QLatin1String("W"), Qt::CaseInsensitive) == 0) lon = -lon;
    } else {
        return {};
    }
    return atCoordinates(lat, lon);
}

QVariantList Places::search(const QString &text, int limit) const
{
    QVariantList out;
    if (!m_count || limit <= 0) return out;
    QString name = text.trimmed(), where;
    // "Paris, France" / "Paris, tx"
    const int comma = name.indexOf(u',');
    if (comma >= 0) {
        where = fold(name.mid(comma + 1));
        name = name.left(comma).trimmed();
    }
    const QByteArray q = fold(name).toUtf8();
    if (q.isEmpty()) return out;
    const QByteArray w = where.toUtf8();

    QHash<QString, bool> ccOk;
    auto whereMatches = [&](const Rec *r) {
        if (w.isEmpty()) return true;
        const QString cc = r->cc();
        auto it = ccOk.constFind(cc);
        bool ok;
        if (it != ccOk.constEnd()) ok = *it;
        else {
            ok = cc.toLower().toUtf8() == w || fold(countryName(cc)).toUtf8().startsWith(w);
            ccOk.insert(cc, ok);
        }
        if (ok) return true;
        if (r->a1() < m_a1Count) {
            const QByteArray a1 = fold(QString::fromUtf8(str(u32(m_data + m_a1 + r->a1() * 4)))).toUtf8();
            return a1.startsWith(w);
        }
        return false;
    };

    // A prefix at the start (1) or at a later word (2); the whole thing (0)
    auto ascMatch = [&](const char *s, bool ascii) {
        const int n = q.size();
        int best = 99;
        for (int at = 0; s[at]; ++at) {
            if (at > 0) {
                const char p = s[at - 1];
                if (p != ' ' && p != '-' && p != '\'' && p != '(') continue;
            }
            int k = 0;
            for (; k < n && s[at + k]; ++k) {
                const char c = ascii ? char(std::tolower(uchar(s[at + k]))) : s[at + k];
                if (c != q[k]) break;
            }
            if (k == n) {
                const int tier = at == 0 ? (s[n] == 0 ? 0 : 1) : 2;
                best = std::min(best, tier);
                if (best == 0 || at == 0) break;
            }
        }
        return best;
    };

    QList<quint32> tiers[5];
    for (quint32 i = 0; i < m_count; ++i) {
        const Rec *r = rec(i);
        const char *s = str(r->name());
        int best = 99;
        bool ascii = true;
        for (const char *p = s; *p; ++p)
            if (uchar(*p) >= 0x80) { ascii = false; break; }
        // 0 the name itself, 1 another name itself or the name's start,
        // 2 another name's start, 3 a later word of the name, 4 of another name
        if (ascii) { best = ascMatch(s, true); if (best == 2) best = 3; }
        // the other names, folded (a name that isn't plain ASCII is among them)
        const char *k = s + std::strlen(s) + 1;
        const char *end = reinterpret_cast<const char *>(m_data + m_strings + m_stringsSize);
        bool first = !ascii;
        while (best > 0 && k < end && *k) {
            const int t = ascMatch(k, false);
            const int tier = first ? (t == 2 ? 3 : t) : (t == 0 ? 1 : t == 1 ? 2 : t == 2 ? 4 : 99);
            best = std::min(best, tier);
            first = false;
            k += std::strlen(k) + 1;
        }
        if (best > 4) continue;
        if (tiers[best].size() >= limit) continue;
        if (!whereMatches(r)) continue;
        tiers[best].append(i);
        if (tiers[0].size() >= limit) break;
    }
    for (const auto &t : tiers)
        for (quint32 i : t) {
            if (out.size() >= limit) return out;
            out.append(toMap(i));
        }
    return out;
}
}
