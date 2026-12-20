// SPDX-License-Identifier: GPL-3.0-or-later
#include "vpnfinder.h"
#include "netextras.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStandardPaths>

#include <archive.h>
#include <archive_entry.h>
#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/err.h>

namespace {
const QString kHelper = QStringLiteral("/usr/libexec/ferrix/ferrix-vpn-run");

struct Spot { double lat = 0, lon = 0; };
struct World
{
    QHash<QString, QString> countries;          // us → United States
    QHash<QString, QString> byName;             // unitedstates → us
    QHash<QString, Spot> cities;                // us/newyork → where
    QHash<QString, Spot> middle;                // us → its first zone's
};

QString squeeze(const QString &s)
{
    QString out;
    for (const QChar c : s.toLower()) if (c.isLetter()) out += c;
    return out;
}

// +404251-0740023 or +4042-07400 as degrees
double degrees(const QString &s, int d)
{
    const double sign = s.startsWith(u'-') ? -1 : 1;
    const QString n = s.mid(1);
    return sign * (n.left(d).toDouble() + n.mid(d, 2).toDouble() / 60.0 + n.mid(d + 2, 2).toDouble() / 3600.0);
}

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

// The file inside a signed profile (an iPhone's or a Mac's): its signature
// isn't what decides here, the person adding it is
QByteArray unwrapped(const QByteArray &data)
{
    if (data.contains("<plist") && data.trimmed().startsWith('<')) return data;
    BIO *in = BIO_new_mem_buf(data.constData(), int(data.size()));
    CMS_ContentInfo *cms = d2i_CMS_bio(in, nullptr);
    QByteArray out;
    if (cms) {
        ASN1_OCTET_STRING **content = CMS_get0_content(cms);
        if (content && *content) out = QByteArray(reinterpret_cast<const char *>(ASN1_STRING_get0_data(*content)), ASN1_STRING_length(*content));
        CMS_ContentInfo_free(cms);
    }
    BIO_free(in);
    ERR_clear_error();
    return out.contains("<plist") ? out : data;
}

bool isConfig(const QString &name) { return name.endsWith(QLatin1String(".ovpn"), Qt::CaseInsensitive) || name.endsWith(QLatin1String(".conf"), Qt::CaseInsensitive); }
}   // namespace

VpnFinder::VpnFinder(QObject *parent) : QObject(parent)
{
    m_settle.setInterval(700);
    connect(&m_settle, &QTimer::timeout, this, &VpnFinder::lookAtDownloads);
}

// ---- Files ------------------------------------------------------------------------------

QVariantMap VpnFinder::read(const QString &path)
{
    const QFileInfo info(path);
    const QString ext = info.suffix().toLower();
    m_files = {};
    m_templates = {};
    if (ext == QLatin1String("zip")) return readZip(path);
    if (ext == QLatin1String("p12") || ext == QLatin1String("pfx") || ext == QLatin1String("mobileconfig") || ext == QLatin1String("sswan")) {
        QFile f(path);
        if (info.size() > 512 * 1024 || !f.open(QIODevice::ReadOnly)) return {{"fileName", info.fileName()}, {"error", tr("Couldn’t read %1.").arg(info.fileName())}};
        const QByteArray data = f.readAll();
        if (ext == QLatin1String("p12") || ext == QLatin1String("pfx")) return {{"fileName", info.fileName()}, {"p12", QString::fromLatin1(data.toBase64())}};
        return NetExtras::instance()->readVpnText(QString::fromUtf8(ext == QLatin1String("mobileconfig") ? unwrapped(data) : data), info.fileName());
    }
    return NetExtras::instance()->readVpnFile(path);
}

void VpnFinder::takeApart(const QString &text, QString *common, QStringList *own)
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

void VpnFinder::whereIs(const QString &name, QString *cc, QString *city)
{
    const World &w = world();
    QString s = name.section(u'/', -1).toLower();
    s.remove(QRegularExpression(QStringLiteral("\\.(ovpn|conf)$")));
    // Words that say nothing about the place
    static const QSet<QString> noise = {QStringLiteral("udp"), QStringLiteral("tcp"), QStringLiteral("wg"), QStringLiteral("ovpn"), QStringLiteral("openvpn"), QStringLiteral("wireguard"), QStringLiteral("vpn"), QStringLiteral("com"),
        QStringLiteral("net"), QStringLiteral("org"), QStringLiteral("prod"), QStringLiteral("free"), QStringLiteral("secure"), QStringLiteral("core"), QStringLiteral("server"), QStringLiteral("my"), QStringLiteral("st"), QStringLiteral("entry"), QStringLiteral("tor"), QStringLiteral("p"), QStringLiteral("br")};
    QStringList words;
    static const QRegularExpression between(QStringLiteral("[^\\p{L}\\p{N}]+"));
    for (const QString &part : s.split(between, Qt::SkipEmptyParts)) {
        static const QRegularExpression shape(QStringLiteral("^(\\p{L}+)\\d*$"));
        const auto m = shape.match(part);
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
        if (c.size() != 2 || !w.countries.contains(c) || (i > 0 && words[0].size() == 2)) continue;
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

QVariantMap VpnFinder::readZip(const QString &path)
{
    const QString fileName = QFileInfo(path).fileName();
    const auto no = [&fileName](const QString &why) { return QVariantMap{{"fileName", fileName}, {"error", why}}; };
    struct archive *a = archive_read_new();
    archive_read_support_format_zip(a);
    if (archive_read_open_filename(a, QFile::encodeName(path).constData(), 1 << 16) != ARCHIVE_OK) {
        archive_read_free(a);
        return no(tr("Couldn’t read %1.").arg(fileName));
    }
    QMap<QString, QByteArray> configs;
    QHash<QString, QByteArray> others;   // certificates and keys beside them, by name
    qint64 total = 0;
    bool tooMuch = false;
    struct archive_entry *e = nullptr;
    while (archive_read_next_header(a, &e) == ARCHIVE_OK) {
        const char *utf8 = archive_entry_pathname_utf8(e);
        const QString name = QString::fromUtf8(utf8 ? utf8 : archive_entry_pathname(e));
        if (archive_entry_filetype(e) != AE_IFREG || name.contains(QLatin1String("__MACOSX")) || name.section(u'/', -1).startsWith(u'.')) continue;
        QByteArray data;
        char buf[16384];
        for (la_ssize_t n; (n = archive_read_data(a, buf, sizeof buf)) > 0;) {
            data.append(buf, n);
            if (data.size() > 256 * 1024) { data.clear(); break; }
        }
        total += data.size();
        if (total > 128ll << 20 || configs.size() > 20000) { tooMuch = true; break; }
        if (data.isEmpty()) continue;
        if (isConfig(name)) configs.insert(name, data);
        else if (others.size() < 64) others.insert(name.section(u'/', -1), data);
    }
    archive_read_free(a);
    if (tooMuch) return no(tr("%1 has more in it than a VPN’s files.").arg(fileName));
    if (configs.isEmpty()) return no(tr("There’s no .ovpn or .conf file in %1.").arg(fileName));
    const auto whole = [&others](const QByteArray &data) {
        return NetExtras::withFiles(QString::fromUtf8(data), [&others](const QString &n) { return others.value(n.section(u'/', -1)); });
    };
    if (configs.size() == 1) {
        QVariantMap r = NetExtras::instance()->readVpnText(whole(configs.first()), configs.firstKey().section(u'/', -1));
        r.insert(QStringLiteral("fileName"), fileName);
        return r;
    }
    // The same place twice, once for TCP: UDP is the quicker one
    static const QRegularExpression tcp(QStringLiteral("(?<![a-z])tcp(?![a-z])"), QRegularExpression::CaseInsensitiveOption);
    QStringList names;
    for (auto it = configs.begin(); it != configs.end(); ++it) {
        QString udp = it.key();
        udp.replace(tcp, QStringLiteral("udp"));
        if (udp != it.key() && configs.contains(udp)) continue;
        names << it.key();
    }
    QHash<QString, int> known;
    QString first;
    for (const QString &name : std::as_const(names)) {
        const QString text = whole(configs.value(name));
        const bool wg = text.contains(QLatin1String("[Interface]"), Qt::CaseInsensitive);
        const QString kind = wg ? QStringLiteral("wireguard") : QStringLiteral("openvpn");
        if (first.isEmpty()) { first = text; m_kind = kind; }
        if (kind != m_kind) continue;
        QString common;
        QStringList own;
        takeApart(text, &common, &own);
        auto it = known.find(common);
        if (it == known.end()) { it = known.insert(common, int(m_templates.size())); m_templates << common; }
        static const QRegularExpression server(QStringLiteral("^(?:remote\\s+|Endpoint\\s*=\\s*\\[?)([^\\s\\]]+?)(?:\\]?:\\d+)?(?:\\s|$)"), QRegularExpression::CaseInsensitiveOption);
        QString host, cc, city;
        for (const QString &l : std::as_const(own)) if (const auto m = server.match(l); m.hasMatch()) { host = m.captured(1); break; }
        whereIs(name, &cc, &city);
        if (cc.isEmpty() && !host.isEmpty()) whereIs(host, &cc, &city);
        m_files << QJsonObject{{"n", name.section(u'/', -1).section(u'.', 0, -2).left(80)}, {"cc", cc}, {"city", city}, {"host", host}, {"t", *it}, {"l", QJsonArray::fromStringList(own)}};
    }
    QVariantMap r = NetExtras::instance()->readVpnText(first, m_kind == QLatin1String("wireguard") ? QStringLiteral("places.conf") : QStringLiteral("places.ovpn"));
    r.remove(QStringLiteral("text"));
    r.insert(QStringLiteral("fileName"), fileName);
    QVariantList files;
    for (int i = 0; i < m_files.size(); ++i) {
        QVariantMap f = m_files.at(i).toObject().toVariantMap();
        f.insert(QStringLiteral("i"), i);
        files << f;
    }
    const QVariantList places = group(files);
    QSet<QString> countries;
    for (const QVariant &p : places) countries.insert(p.toMap().value(QStringLiteral("cc")).toString());
    countries.remove(QString());
    r.insert(QStringLiteral("places"), places);
    r.insert(QStringLiteral("count"), m_files.size());
    r.insert(QStringLiteral("countries"), countries.size());
    r.insert(QStringLiteral("kind"), m_kind);
    return r;
}

void VpnFinder::addPlaces(const QVariantMap &vpn, bool connectNow)
{
    if (m_files.isEmpty()) return;
    QVariantMap o = vpn;
    o.insert(QStringLiteral("kind"), m_kind);
    o.insert(QStringLiteral("templates"), m_templates.toVariantList());
    o.insert(QStringLiteral("files"), m_files.toVariantList());
    NetExtras::instance()->createVpn(o, connectNow);
}

// ---- Places -----------------------------------------------------------------------------

QString VpnFinder::countryName(const QString &cc) const { return world().countries.value(cc.toLower(), cc.toUpper()); }

QVariantList VpnFinder::group(const QVariantList &files) const
{
    const World &w = world();
    struct Place { QString cc, city; QList<QVariantMap> in; };
    QMap<QString, Place> by;
    for (const QVariant &v : files) {
        const QVariantMap f = v.toMap();
        const QString cc = f.value(QStringLiteral("cc")).toString(), city = f.value(QStringLiteral("city")).toString();
        // (nothing known about it: a place of its own, by its file's name)
        const QString name = cc.isEmpty() ? f.value(QStringLiteral("n")).toString() : city;
        Place &p = by[(cc.isEmpty() ? QStringLiteral("~") : w.countries.value(cc, cc)) + u'\t' + name];
        p.cc = cc;
        p.city = name;
        p.in << f;
    }
    QVariantList out;
    for (auto it = by.begin(); it != by.end(); ++it) {
        const Place &p = it.value();
        // Any one of its servers: not the first, or everyone would be on it
        const QVariantMap one = p.in.at(QRandomGenerator::global()->bounded(p.in.size()));
        QVariantMap o{{"key", p.cc + u'/' + p.city}, {"cc", p.cc}, {"country", p.cc.isEmpty() ? QString() : countryName(p.cc)}, {"city", p.city}, {"count", p.in.size()},
                      {"i", one.value(QStringLiteral("i"))}, {"host", one.value(QStringLiteral("host"))}};
        QString plain = squeeze(p.city.normalized(QString::NormalizationForm_D).remove(QRegularExpression(QStringLiteral("\\p{Mn}"))));
        const auto spot = w.cities.constFind(p.cc + u'/' + plain);
        if (spot != w.cities.constEnd() || w.middle.contains(p.cc)) {
            const Spot s = spot != w.cities.constEnd() ? *spot : w.middle.value(p.cc);
            o.insert(QStringLiteral("lat"), s.lat);
            o.insert(QStringLiteral("lon"), s.lon);
        }
        out << o;
    }
    return out;
}

void VpnFinder::measure(const QStringList &hosts)
{
    if (hosts.isEmpty()) return;
    auto *p = new QProcess(this);
    p->setProgram(kHelper);
    p->setArguments({QStringLiteral("--ping")});
    p->setStandardErrorFile(QProcess::nullDevice());
    connect(p, &QProcess::readyReadStandardOutput, this, [this, p] {
        QVariantMap got;
        while (p->canReadLine()) {
            const QList<QByteArray> l = p->readLine().trimmed().split(' ');
            if (l.size() == 2) got.insert(QString::fromUtf8(l[0]), l[1].toDouble());
        }
        if (!got.isEmpty()) emit measured(got);
    });
    const auto over = [this, p] { if (p->property("over").toBool()) return; p->setProperty("over", true); p->deleteLater(); --m_measuring; emit measuringChanged(); };
    connect(p, &QProcess::finished, this, over);
    connect(p, &QProcess::errorOccurred, this, [p, over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(); });
    ++m_measuring;
    emit measuringChanged();
    p->start();
    p->write(hosts.mid(0, 400).join(u'\n').toUtf8() + '\n');
    p->closeWriteChannel();
}

// ---- Which kind answers -------------------------------------------------------------------

void VpnFinder::stopProbe()
{
    if (m_probe) { m_probe->disconnect(this); m_probe->kill(); m_probe->deleteLater(); m_probe = nullptr; }
    if (m_probing) { m_probing = false; emit probingChanged(); }
}

void VpnFinder::probe(const QString &address)
{
    stopProbe();
    auto *p = m_probe = new QProcess(this);
    p->setProgram(kHelper);
    p->setArguments({QStringLiteral("--probe"), address.trimmed()});
    p->setStandardErrorFile(QProcess::nullDevice());
    const auto over = [this, p] {
        if (m_probe != p) return;
        const QVariantMap r = QJsonDocument::fromJson(p->readAllStandardOutput()).object().toVariantMap();
        m_probe = nullptr;
        p->deleteLater();
        m_probing = false;
        emit probingChanged();
        emit probed(r.isEmpty() ? QVariantMap{{"error", tr("Ferrix couldn’t look at that address.")}} : r);
    };
    connect(p, &QProcess::finished, this, over);
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(); });
    m_probing = true;
    emit probingChanged();
    p->start();
}

// ---- A file that just arrived ---------------------------------------------------------------

void VpnFinder::watchDownloads(bool on)
{
    m_sizes.clear();
    m_settle.stop();
    delete m_downloads;
    m_downloads = nullptr;
    if (!on) return;
    const QString dir = QStandardPaths::writableLocation(QStandardPaths::DownloadLocation);
    m_since = QDateTime::currentMSecsSinceEpoch() - 1000;
    m_downloads = new QFileSystemWatcher({dir}, this);
    connect(m_downloads, &QFileSystemWatcher::directoryChanged, this, [this] { m_settle.start(); });
}

void VpnFinder::lookAtDownloads()
{
    // Told of a file once it has stopped growing (a browser writes it bit by bit)
    static const QStringList wanted = {QStringLiteral("*.ovpn"), QStringLiteral("*.conf"), QStringLiteral("*.zip"), QStringLiteral("*.mobileconfig"), QStringLiteral("*.sswan")};
    bool growing = false;
    const QFileInfoList list = QDir(QStandardPaths::writableLocation(QStandardPaths::DownloadLocation)).entryInfoList(wanted, QDir::Files, QDir::Time);
    for (const QFileInfo &f : list) {
        if (f.lastModified().toMSecsSinceEpoch() < m_since && f.metadataChangeTime().toMSecsSinceEpoch() < m_since) continue;
        const qint64 before = m_sizes.value(f.filePath(), -1);
        if (before == -2) continue;                       // told already
        if (f.size() == 0 || before != f.size() || QFile::exists(f.filePath() + QStringLiteral(".part"))) {
            m_sizes.insert(f.filePath(), f.size());
            growing = true;
            continue;
        }
        m_sizes.insert(f.filePath(), -2);
        emit arrived(f.filePath());
    }
    if (!growing) m_settle.stop();
}
