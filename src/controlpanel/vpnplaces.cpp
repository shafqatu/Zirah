// SPDX-License-Identifier: GPL-3.0-or-later
#include "vpnplaces.h"

#include <QFile>
#include <QRegularExpression>
#include <QSet>

namespace places {
QString squeeze(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower()) if (c.isLetter()) out += c;
    return out;
}

namespace {
// +404251-0740023 or +4042-07400 as degrees
double degrees(const QString &s, int d)
{
    const double sign = s.startsWith(u'-') ? -1 : 1;
    const QString n = s.mid(1);
    return sign * (n.left(d).toDouble() + n.mid(d, 2).toDouble() / 60.0 + n.mid(d + 2, 2).toDouble() / 3600.0);
}

}   // namespace

const World &world()
{
    static const World w = [] {
        World w;
        const auto lines = [](const QString &name) {
            QFile f(QStringLiteral("/usr/share/zoneinfo/") + name);
            return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()).split(u'\n', Qt::SkipEmptyParts) : QStringList();
        };
        for (const QString &l : lines(QStringLiteral("iso3166.tab"))) {
            if (l.startsWith(u'#')) continue;
            const QString cc = l.section(u'\t', 0, 0).toLower();
            const QString name = l.section(u'\t', 1, 1);
            w.countries.insert(cc, name);
            w.byName.insert(squeeze(name), cc);
        }
        // The short names files use, and how the list writes them
        for (const auto &[name, cc] : {std::pair{"usa", "us"}, {"unitedstates", "us"}, {"uk", "gb"}, {"unitedkingdom", "gb"}, {"greatbritain", "gb"}, {"england", "gb"},
                                       {"korea", "kr"}, {"southkorea", "kr"}, {"czechia", "cz"}, {"czechrepublic", "cz"}, {"russia", "ru"}, {"vietnam", "vn"}, {"turkey", "tr"},
                                       {"hongkong", "hk"}, {"macedonia", "mk"}, {"northmacedonia", "mk"}, {"bosnia", "ba"}, {"uae", "ae"}, {"unitedarabemirates", "ae"},
                                       {"moldova", "md"}, {"taiwan", "tw"}, {"brunei", "bn"}, {"laos", "la"}, {"isleofman", "im"}, {"macau", "mo"}})
            w.byName.insert(QLatin1String(name), QLatin1String(cc));
        w.countries.insert(QStringLiteral("gb"), QStringLiteral("United Kingdom"));
        w.countries.insert(QStringLiteral("kr"), QStringLiteral("South Korea"));
        for (const QString &l : lines(QStringLiteral("zone.tab"))) {
            if (l.startsWith(u'#')) continue;
            const QString cc = l.section(u'\t', 0, 0).toLower(), at = l.section(u'\t', 1, 1), city = squeeze(l.section(u'\t', 2, 2).section(u'/', -1));
            const qsizetype split = at.indexOf(QRegularExpression(QStringLiteral("[+-]")), 1);
            if (split < 0) continue;
            const Spot s{degrees(at.left(split), 2), degrees(at.mid(split), 3)};
            w.cities.insert(cc + u'/' + city, s);
            if (!w.middle.contains(cc)) w.middle.insert(cc, s);
        }
        // Server cities that aren't anyone's time zone
        for (const auto &[key, lat, lon] : {std::tuple{"de/frankfurt", 50.1, 8.7}, {"us/dallas", 32.8, -96.8}, {"us/miami", 25.8, -80.2}, {"us/seattle", 47.6, -122.3}, {"us/atlanta", 33.7, -84.4},
                                            {"us/sanjose", 37.3, -121.9}, {"us/ashburn", 39.0, -77.5}, {"us/houston", 29.8, -95.4}, {"us/saltlakecity", 40.8, -111.9}, {"us/lasvegas", 36.2, -115.1},
                                            {"us/sanfrancisco", 37.8, -122.4}, {"us/washington", 38.9, -77.0}, {"us/boston", 42.4, -71.1}, {"gb/manchester", 53.5, -2.2}, {"it/milan", 45.5, 9.2},
                                            {"es/barcelona", 41.4, 2.2}, {"fr/marseille", 43.3, 5.4}, {"fr/bordeaux", 44.8, -0.6}, {"ca/montreal", 45.5, -73.6}, {"se/gothenburg", 57.7, 12.0},
                                            {"se/malmo", 55.6, 13.0}, {"de/dusseldorf", 51.2, 6.8}, {"de/munich", 48.1, 11.6}, {"jp/osaka", 34.7, 135.5}, {"in/mumbai", 19.1, 72.9}, {"in/delhi", 28.6, 77.2},
                                            {"no/stavanger", 59.0, 5.7}, {"ch/geneva", 46.2, 6.1}, {"es/valencia", 39.5, -0.4}, {"gb/glasgow", 55.9, -4.3}, {"pt/porto", 41.1, -8.6}})
            w.cities.insert(QLatin1String(key), Spot{lat, lon});
        return w;
    }();
    return w;
}

namespace {
// The short names of cities that providers' servers carry (airports' mostly)
QString cityOf(const QString &code)
{
    static const QHash<QString, QString> codes = [] {
        QHash<QString, QString> h;
        const char *list = "nyc New York;lax Los Angeles;chi Chicago;ord Chicago;dal Dallas;dfw Dallas;mia Miami;sea Seattle;sjc San Jose;atl Atlanta;den Denver;phx Phoenix;slc Salt Lake City;"
                           "hou Houston;was Washington;qas Ashburn;rag Raleigh;bos Boston;buf Buffalo;clt Charlotte;dtw Detroit;las Las Vegas;sfo San Francisco;txc McAllen;uyk Secaucus;phi Philadelphia;tpa Tampa;"
                           "ams Amsterdam;fra Frankfurt;ber Berlin;dus Düsseldorf;muc Munich;lon London;lhr London;mnc Manchester;gla Glasgow;edi Edinburgh;mma Malmö;got Gothenburg;sto Stockholm;osl Oslo;svg Stavanger;"
                           "cph Copenhagen;hel Helsinki;tll Tallinn;rix Riga;vno Vilnius;waw Warsaw;prg Prague;bts Bratislava;bud Budapest;vie Vienna;zrh Zurich;gva Geneva;par Paris;mrs Marseille;bod Bordeaux;"
                           "mad Madrid;bcn Barcelona;vlc Valencia;lis Lisbon;opo Porto;mil Milan;mxp Milan;rom Rome;fco Rome;pmo Palermo;ath Athens;sof Sofia;buh Bucharest;otp Bucharest;beg Belgrade;zag Zagreb;"
                           "iev Kyiv;ist Istanbul;tlv Tel Aviv;dub Dublin;bru Brussels;lux Luxembourg;rkv Reykjavik;syd Sydney;mel Melbourne;bne Brisbane;per Perth;adl Adelaide;akl Auckland;tyo Tokyo;osa Osaka;"
                           "sin Singapore;hkg Hong Kong;sel Seoul;tpe Taipei;bkk Bangkok;kul Kuala Lumpur;jkt Jakarta;mnl Manila;han Hanoi;bom Mumbai;del Delhi;dxb Dubai;jnb Johannesburg;cai Cairo;los Lagos;nbo Nairobi;"
                           "sao São Paulo;rio Rio de Janeiro;for Fortaleza;bue Buenos Aires;scl Santiago;bog Bogotá;lim Lima;mex Mexico City;qro Querétaro;tor Toronto;yyz Toronto;mtr Montreal;yul Montreal;van Vancouver;yvr Vancouver";
        for (const QString &e : QString::fromUtf8(list).split(u';')) h.insert(e.left(3), e.mid(4));
        return h;
    }();
    return codes.value(code);
}
}   // namespace

void takeApart(const QString &text, QString *common, QStringList *own)
{
    static const QRegularExpression differs(QStringLiteral("^\\s*(remote|verify-x509-name|tls-remote|PrivateKey|PublicKey|PresharedKey|Endpoint|Address|DNS)\\b"), QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression remark(QStringLiteral("^\\s*([#;].*)?$"));
    for (QString l : text.split(u'\n')) {
        if (l.endsWith(u'\r')) l.chop(1);
        if (remark.match(l).hasMatch()) continue;
        if (differs.match(l).hasMatch() || l.startsWith(QLatin1String("@@"))) {
            *common += QStringLiteral("@@%1\n").arg(own->size());
            own->append(l.trimmed());
        } else {
            *common += l + u'\n';
        }
    }
}

void whereIs(const QString &name, QString *cc, QString *city)
{
    const World &w = world();
    QString s = name.section(u'/', -1).toLower();
    s.remove(QRegularExpression(QStringLiteral("\\.(ovpn|conf)$")));
    // ("us9123.nordvpn.com.udp": the provider's own site isn't a city)
    static const QRegularExpression site(QStringLiteral("(^|\\.)[a-z0-9-]+\\.(com|net|org|io|co|me|app)(?![a-z0-9])"));
    s.replace(site, QStringLiteral("."));
    // Words that say nothing about the place
    static const QSet<QString> noise = {QStringLiteral("udp"), QStringLiteral("tcp"), QStringLiteral("wg"), QStringLiteral("ovpn"), QStringLiteral("openvpn"), QStringLiteral("wireguard"), QStringLiteral("vpn"), QStringLiteral("com"),
        QStringLiteral("net"), QStringLiteral("org"), QStringLiteral("prod"), QStringLiteral("free"), QStringLiteral("secure"), QStringLiteral("core"), QStringLiteral("server"), QStringLiteral("my"), QStringLiteral("st"), QStringLiteral("entry"), QStringLiteral("tor"), QStringLiteral("p"), QStringLiteral("br")};
    QStringList words;
    static const QRegularExpression between(QStringLiteral("[^\\p{L}\\p{N}]+"));
    for (const QString &part : s.split(between, Qt::SkipEmptyParts)) {
        static const QRegularExpression shape(QStringLiteral("^(\\p{L}+)\\d*$"));
        const auto m = shape.match(part);
        // ("my_expressvpn_japan_-_tokyo": the provider's name, and not Malaysia)
        if (part.size() > 3 && part.endsWith(QLatin1String("vpn"))) { if (!words.isEmpty() && words.last() == QLatin1String("my")) words.removeLast(); continue; }
        if (m.hasMatch()) words << m.captured(1);
        else words << QString();   // a number: what came before it isn't joined with what follows
    }
    const auto title = [](const QStringList &l) {
        QStringList out;
        for (const QString &x : l) out << x.left(1).toUpper() + x.mid(1);
        return out.join(u' ');
    };
    const auto rest = [&](qsizetype from) {
        QStringList l;
        for (qsizetype i = from; i < words.size(); ++i) {
            if (words[i].isEmpty() || (noise.contains(words[i]) && words[i] != QLatin1String("st"))) break;
            if (l.isEmpty() && words[i].size() == 3 && !cityOf(words[i]).isEmpty()) return cityOf(words[i]);
            l << words[i];
            if (l.size() == 4) break;
        }
        // (one short piece that isn't a city's is a server's own label)
        return l.size() == 1 && l[0].size() < 4 ? QString() : title(l);
    };
    // A country's two letters first, after the provider's name at most
    for (qsizetype i = 0; i < qMin<qsizetype>(2, words.size()); ++i) {
        QString c = words[i] == QLatin1String("uk") ? QStringLiteral("gb") : words[i];
        if (c.size() != 2 || !w.countries.contains(c) || (i > 0 && words[0].size() == 2 && !noise.contains(words[0]))) continue;
        *cc = c;
        *city = rest(i + 1);
        // "ch-us-01": through Switzerland, out in the United States; the way out counts
        if (i + 1 < words.size() && words[i + 1].size() == 2 && w.countries.contains(words[i + 1] == QLatin1String("uk") ? QStringLiteral("gb") : words[i + 1])) {
            *cc = words[i + 1] == QLatin1String("uk") ? QStringLiteral("gb") : words[i + 1];
            *city = rest(i + 2);
        }
        return;
    }
    // Or its name, the longest that fits
    for (qsizetype i = 0; i < words.size(); ++i)
        for (qsizetype n = qMin<qsizetype>(4, words.size() - i); n > 0; --n) {
            const QString key = words.mid(i, n).join(QString());
            if (key.size() < 2 || words.mid(i, n).contains(QString()) || !w.byName.contains(key)) continue;
            *cc = w.byName.value(key);
            *city = rest(i + n);
            return;
        }
    // Or a city alone, known from the time zones' list
    for (qsizetype i = 0; i < words.size(); ++i)
        for (qsizetype n = qMin<qsizetype>(3, words.size() - i); n > 0; --n) {
            const QString key = u'/' + words.mid(i, n).join(QString());
            if (key.size() < 5) continue;
            for (auto it = w.cities.begin(); it != w.cities.end(); ++it)
                if (it.key().endsWith(key) && it.key().size() == key.size() + 2) {
                    *cc = it.key().left(2);
                    *city = title(words.mid(i, n));
                    return;
                }
        }
}
}   // namespace places
