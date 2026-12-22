// SPDX-License-Identifier: GPL-3.0-or-later
#include "vpnfinder.h"
#include "netextras.h"
#include "vpnplaces.h"

#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QJsonObject>
#include <QProcess>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSettings>
#include <QUrl>
#include <QStandardPaths>

#include <archive.h>
#include <archive_entry.h>
#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/err.h>

namespace {
const QString kHelper = QStringLiteral("/usr/libexec/zirah/zirah-vpn-run");
// The person's own addresses for providers' pages
QString pagesFile() { return QStandardPaths::writableLocation(QStandardPaths::ConfigLocation) + QStringLiteral("/zirah/vpn-pages.conf"); }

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
    QSettings own(pagesFile(), QSettings::IniFormat);
    own.beginGroup(QStringLiteral("pages"));
    for (const QString &id : own.childKeys()) m_pages.insert(id, own.value(id).toString());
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
        places::takeApart(text, &common, &own);
        auto it = known.find(common);
        if (it == known.end()) { it = known.insert(common, int(m_templates.size())); m_templates << common; }
        static const QRegularExpression server(QStringLiteral("^(?:remote\\s+|Endpoint\\s*=\\s*\\[?)([^\\s\\]]+?)(?:\\]?:\\d+)?(?:\\s|$)"), QRegularExpression::CaseInsensitiveOption);
        QString host, cc, city;
        for (const QString &l : std::as_const(own)) if (const auto m = server.match(l); m.hasMatch()) { host = m.captured(1); break; }
        places::whereIs(name, &cc, &city);
        if (cc.isEmpty() && !host.isEmpty()) places::whereIs(host, &cc, &city);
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

QString VpnFinder::countryName(const QString &cc) const { return places::world().countries.value(cc.toLower(), cc.toUpper()); }

QVariantList VpnFinder::group(const QVariantList &files) const
{
    const places::World &w = places::world();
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
        QString plain = places::squeeze(p.city.normalized(QString::NormalizationForm_D).remove(QRegularExpression(QStringLiteral("\\p{Mn}"))));
        const auto spot = w.cities.constFind(p.cc + u'/' + plain);
        if (spot != w.cities.constEnd() || w.middle.contains(p.cc)) {
            const places::Spot s = spot != w.cities.constEnd() ? *spot : w.middle.value(p.cc);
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
        emit probed(r.isEmpty() ? QVariantMap{{"error", tr("Zirah couldn’t look at that address.")}} : r);
    };
    connect(p, &QProcess::finished, this, over);
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(); });
    m_probing = true;
    emit probingChanged();
    p->start();
}

// ---- A provider's page -------------------------------------------------------------------------

QString VpnFinder::setPage(const QString &provider, const QString &url)
{
    static const QRegularExpression idOk(QStringLiteral("^[a-z0-9]{1,24}$"));
    if (!idOk.match(provider).hasMatch()) return tr("That isn’t a provider Zirah knows.");
    QString text = url.trimmed();
    if (!text.isEmpty() && !text.contains(QLatin1String("://"))) text.prepend(QLatin1String("https://"));
    const QUrl u(text, QUrl::StrictMode);
    if (!text.isEmpty()) {
        if (text.size() > 400 || !u.isValid() || u.host().isEmpty() || !u.host().contains(QLatin1Char('.')) || !u.userInfo().isEmpty())
            return tr("That doesn’t look like a web address.");
        if (u.scheme() != QLatin1String("https")) return tr("Only https:// addresses: an account page needs a safe connection.");
        text = u.toString(QUrl::FullyEncoded);
    }
    QSettings own(pagesFile(), QSettings::IniFormat);
    own.beginGroup(QStringLiteral("pages"));
    if (text.isEmpty()) { own.remove(provider); m_pages.remove(provider); }
    else { own.setValue(provider, text); m_pages.insert(provider, text); }
    own.endGroup();
    own.sync();
    if (own.status() != QSettings::NoError) return tr("The address couldn’t be saved.");
    emit pagesChanged();
    return QString();
}

void VpnFinder::reach(const QString &url)
{
    if (m_reach) { m_reach->disconnect(this); m_reach->kill(); m_reach->deleteLater(); }
    auto *p = m_reach = new QProcess(this);
    p->setProgram(kHelper);
    p->setArguments({QStringLiteral("--reach"), url});
    p->setStandardErrorFile(QProcess::nullDevice());
    const auto over = [this, p, url] {
        if (m_reach != p) return;
        QVariantMap r = QJsonDocument::fromJson(p->readAllStandardOutput()).object().toVariantMap();
        m_reach = nullptr;
        p->deleteLater();
        // (no answer from the helper: nothing is said, as if it answered)
        if (r.isEmpty()) r = {{"ok", true}, {"step", QString()}};
        r.insert(QStringLiteral("url"), url);
        emit reached(r);
    };
    connect(p, &QProcess::finished, this, over);
    connect(p, &QProcess::errorOccurred, this, [over](QProcess::ProcessError e) { if (e == QProcess::FailedToStart) over(); });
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
