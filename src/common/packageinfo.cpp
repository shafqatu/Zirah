#include "packageinfo.h"
#include "../printbox/fits.h"

#include "debversion.h"
#include "peinfo.h"

#include <algorithm>
#include <QBuffer>
#include <QCoreApplication>
#include <QCryptographicHash>
#include <QDateTime>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QImageWriter>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QMap>
#include <QMutex>
#include <QProcess>
#include <QSaveFile>
#include <QSet>
#include <QRegularExpression>
#include <QStandardPaths>
#include <QSysInfo>

#include <cstring>
#include <map>
#include <mutex>
#include <set>

#ifdef ZIRAH_HAVE_ARCHIVE
#include <archive.h>
#include <archive_entry.h>
#endif

namespace zirah
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("zirah::PackageInfo", s); }

constexpr qint64 kMaxDesktopBytes = 256 * 1024;
constexpr qint64 kMaxIconBytes = 2 * 1024 * 1024;
constexpr qint64 kMaxCollected = 48 * 1024 * 1024;
constexpr int kReadLimitMs = 120000;

struct Ran
{
    int status = -1;
    QByteArray out;
};

Ran run(const QString &program, const QStringList &args, int timeoutMs = 20000)
{
    Ran r;
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.start(program, args);
    if (!p.waitForStarted(5000)) return r;
    if (!p.waitForFinished(timeoutMs)) {
        p.kill();
        p.waitForFinished(1000);
        return r;
    }
    r.status = p.exitStatus() == QProcess::NormalExit ? p.exitCode() : -1;
    r.out = p.readAllStandardOutput();
    return r;
}

// ---- cache ---------------------------------------------------------------------------
QMutex s_lock;
QHash<QString, PackageInfo> s_memory;

QString cacheRoot()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericCacheLocation) + QStringLiteral("/zirah/packages");
}

QString cacheKey(const QFileInfo &fi)
{
    const QString id = fi.absoluteFilePath() + u'\n' + QString::number(fi.lastModified().toMSecsSinceEpoch()) + u'\n'
                     + QString::number(fi.size());
    return QString::fromLatin1(QCryptographicHash::hash(id.toUtf8(), QCryptographicHash::Sha256).toHex());
}

PackageInfo fromDisk(const QString &key)
{
    QFile f(cacheRoot() + u'/' + key + QStringLiteral("/info.json"));
    if (!f.open(QIODevice::ReadOnly) || f.size() > 512 * 1024) return {};
    const QJsonObject o = QJsonDocument::fromJson(f.readAll()).object();
    // Read by an older Zirah, which didn't look for what a package adds to the system (2), or at
    // the chips of its programs (3: the printer box decides by them)
    if (o.value(QStringLiteral("format")).toInt() < 3) return {};
    PackageInfo info = PackageInfo::fromJson(o);
    if (!info.iconPath.isEmpty()) {
        // Stored as a name inside the entry's folder
        const QString icon = cacheRoot() + u'/' + key + u'/' + QFileInfo(info.iconPath).fileName();
        info.iconPath = QFileInfo::exists(icon) ? icon : QString();
    }
    return info;
}

// Once per run: entries not written for 90 days go
void pruneOldEntries()
{
    static std::once_flag once;
    std::call_once(once, [] {
        const QDateTime cutoff = QDateTime::currentDateTime().addDays(-90);
        for (const QFileInfo &d : QDir(cacheRoot()).entryInfoList(QDir::Dirs | QDir::NoDotAndDotDot))
            if (d.lastModified() < cutoff) QDir(d.absoluteFilePath()).removeRecursively();
    });
}

void toDisk(const QString &key, PackageInfo &info, const QByteArray &icon, const QString &iconExt)
{
    const QString dir = cacheRoot() + u'/' + key;
    if (!QDir().mkpath(dir)) return;
    QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
    if (!icon.isEmpty()) {
        QSaveFile f(dir + QStringLiteral("/icon.") + iconExt);
        if (f.open(QIODevice::WriteOnly) && f.write(icon) == icon.size() && f.commit()) info.iconPath = f.fileName();
    }
    QSaveFile f(dir + QStringLiteral("/info.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(info.toJson()).toJson(QJsonDocument::Compact));
        f.commit();
    }
    pruneOldEntries();
}

// ---- reading a Debian package -------------------------------------------------------
// The stream of a child process, read in order without holding all of it
class PipeReader
{
  public:
    explicit PipeReader(QProcess &p) : m_p(p) { m_timer.start(); }

    QByteArray read(qint64 n)
    {
        while (m_buf.size() - m_pos < n)
            if (!more()) return {};
        const QByteArray out = m_buf.mid(m_pos, n);
        m_pos += n;
        compact();
        return out;
    }
    bool skip(qint64 n)
    {
        while (n > 0) {
            const qint64 avail = m_buf.size() - m_pos;
            if (avail == 0) {
                m_buf.clear();
                m_pos = 0;
                if (!more()) return false;
                continue;
            }
            const qint64 take = qMin(avail, n);
            m_pos += take;
            n -= take;
        }
        compact();
        return true;
    }

  private:
    bool more()
    {
        if (m_timer.hasExpired(kReadLimitMs)) return false;
        if (m_p.bytesAvailable() == 0 && !m_p.waitForReadyRead(15000) && m_p.bytesAvailable() == 0) return false;
        m_buf.append(m_p.readAll());
        return true;
    }
    void compact()
    {
        if (m_pos > 1024 * 1024) {
            m_buf.remove(0, m_pos);
            m_pos = 0;
        }
    }
    QProcess &m_p;
    QByteArray m_buf;
    qint64 m_pos = 0;
    QElapsedTimer m_timer;
};

qint64 tarNumber(const char *p, int len)
{
    if (static_cast<unsigned char>(p[0]) & 0x80) {   // base-256, for big files
        qint64 v = 0;
        for (int i = 1; i < len; ++i) v = (v << 8) | static_cast<unsigned char>(p[i]);
        return v;
    }
    qint64 v = 0;
    int i = 0;
    while (i < len && (p[i] == ' ' || p[i] == 0)) ++i;
    for (; i < len && p[i] >= '0' && p[i] <= '7'; ++i) v = v * 8 + (p[i] - '0');
    return v;
}

QString tarString(const char *p, int len)
{
    return QString::fromUtf8(p, qstrnlen(p, len));
}

QString normalized(QString name)
{
    while (name.startsWith(QStringLiteral("./"))) name.remove(0, 2);
    while (name.startsWith(u'/')) name.remove(0, 1);
    return name;
}

// "[Desktop Entry]" keys of a desktop file
QHash<QString, QString> desktopEntry(const QByteArray &bytes)
{
    QHash<QString, QString> kv;
    bool inside = false;
    for (const QByteArray &raw : bytes.split('\n')) {
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.startsWith(u'[')) { inside = line == QStringLiteral("[Desktop Entry]"); continue; }
        if (!inside || line.isEmpty() || line.startsWith(u'#')) continue;
        const int eq = line.indexOf(u'=');
        if (eq > 0) kv.insert(line.left(eq).trimmed(), line.mid(eq + 1).trimmed());
    }
    return kv;
}

QString localized(const QHash<QString, QString> &kv, const QString &key)
{
    const QString lang = QLocale::system().name();          // en_US
    const QString shortLang = lang.section(u'_', 0, 0);     // en
    for (const QString &k : {key + u'[' + lang + u']', key + u'[' + shortLang + u']', key})
        if (kv.contains(k) && !kv.value(k).isEmpty()) return kv.value(k);
    return {};
}

bool isDesktopPath(const QString &name)
{
    return name.startsWith(QStringLiteral("usr/share/applications/")) && name.endsWith(QStringLiteral(".desktop"));
}

// Desktop entries with the package's own ("foot.desktop", "org.example.Foot.desktop") before the rest
[[maybe_unused]] QStringList ownFirst(QStringList paths, const QString &package)
{
    std::stable_partition(paths.begin(), paths.end(), [&package](const QString &path) {
        const QString id = path.section(u'/', -1).chopped(8);
        return id.compare(package, Qt::CaseInsensitive) == 0 || id.section(u'.', -1).compare(package, Qt::CaseInsensitive) == 0;
    });
    return paths;
}

bool isIconCandidate(const QString &name)
{
    const bool image = name.endsWith(QStringLiteral(".png")) || name.endsWith(QStringLiteral(".svg"));
    if (!image) return false;
    if (name.startsWith(QStringLiteral("usr/share/pixmaps/"))) return name.count(u'/') == 3;
    if (!name.startsWith(QStringLiteral("usr/share/icons/hicolor/"))) return false;
    static const QStringList sizes{QStringLiteral("scalable"), QStringLiteral("256x256"), QStringLiteral("128x128"),
                                   QStringLiteral("96x96"), QStringLiteral("64x64"), QStringLiteral("48x48")};
    const QStringList parts = name.split(u'/');   // usr share icons hicolor SIZE apps FILE
    return parts.size() == 7 && sizes.contains(parts.at(4)) && parts.at(5) == QStringLiteral("apps");
}

// The icon files to look for, best first
QStringList iconPaths(QString icon)
{
    if (icon.isEmpty()) return {};
    if (icon.startsWith(u'/')) return {normalized(icon)};
    for (const char *ext : {".png", ".svg", ".xpm"})
        if (icon.endsWith(QLatin1String(ext))) icon.chop(4);
    if (icon.contains(u'/')) return {};
    QStringList out;
    out << QStringLiteral("usr/share/icons/hicolor/scalable/apps/%1.svg").arg(icon);
    for (const char *size : {"256x256", "128x128", "96x96", "64x64", "48x48"}) {
        out << QStringLiteral("usr/share/icons/hicolor/%1/apps/%2.png").arg(QLatin1String(size), icon);
        out << QStringLiteral("usr/share/icons/hicolor/%1/apps/%2.svg").arg(QLatin1String(size), icon);
    }
    out << QStringLiteral("usr/share/pixmaps/%1.png").arg(icon) << QStringLiteral("usr/share/pixmaps/%1.svg").arg(icon);
    return out;
}

QMap<QString, QString> controlFields(const QByteArray &out)
{
    QMap<QString, QString> fields;
    QString last;
    for (const QByteArray &raw : out.split('\n')) {
        const QString line = QString::fromUtf8(raw);
        if (line.isEmpty()) continue;
        if (line.startsWith(u' ') || line.startsWith(u'\t')) {
            if (!last.isEmpty()) fields[last] += u' ' + line.trimmed();
            continue;
        }
        const int colon = line.indexOf(u':');
        if (colon <= 0) continue;
        last = line.left(colon).trimmed();
        fields.insert(last, line.mid(colon + 1).trimmed());
    }
    return fields;
}

// ---- what a package would add to the system itself ----------------------------------
// Things a sealed /usr can't take and a Linux box can't hold: drivers for
// the kernel, services the system runs as administrator, setuid helpers,
// sign-in modules, printer and scanner drivers. Seen from the package's
// file list (path and mode) and its install scripts; nothing is run.
struct Needs
{
    QStringList codes, details;
    void add(const QString &code, const QString &detail)
    {
        if (!codes.contains(code)) codes << code;
        if (details.size() < 6 && !detail.isEmpty() && !details.contains(detail)) details << detail;
    }
};

bool startsWithAny(const QString &p, std::initializer_list<const char *> prefixes)
{
    for (const char *x : prefixes)
        if (p.startsWith(QLatin1String(x))) return true;
    return false;
}

// path: inside the package, without a leading "/" or "./"
void notePath(Needs &n, const QString &path, quint32 mode, bool regular)
{
    const QString p = path;
    const QString file = p.section(u'/', -1);
    if (startsWithAny(p, {"lib/modules/", "usr/lib/modules/"}) && p.contains(QLatin1String(".ko"))) n.add(QStringLiteral("kernel"), u'/' + p);
    if (p.startsWith(QLatin1String("usr/src/")) && file == QLatin1String("dkms.conf")) n.add(QStringLiteral("kernel"), u'/' + p);
    if (startsWithAny(p, {"etc/modprobe.d/", "lib/modprobe.d/", "usr/lib/modprobe.d/", "etc/modules-load.d/", "usr/lib/modules-load.d/"})
        && regular)
        n.add(QStringLiteral("kernel"), u'/' + p);
    if (p.startsWith(QLatin1String("boot/")) && regular) n.add(QStringLiteral("kernel"), u'/' + p);
    if (startsWithAny(p, {"lib/firmware/", "usr/lib/firmware/"}) && regular) n.add(QStringLiteral("firmware"), u'/' + p);
    if (startsWithAny(p, {"lib/systemd/system/", "usr/lib/systemd/system/", "etc/systemd/system/"}) && !p.endsWith(u'/')
        && (file.endsWith(QLatin1String(".service")) || file.endsWith(QLatin1String(".socket")) || file.endsWith(QLatin1String(".timer"))
            || file.endsWith(QLatin1String(".path"))))
        n.add(QStringLiteral("service"), u'/' + p);
    if (startsWithAny(p, {"etc/init.d/", "etc/rc.d/init.d/"}) && regular) n.add(QStringLiteral("init"), u'/' + p);
    if ((p.contains(QLatin1String("/security/pam_")) && file.endsWith(QLatin1String(".so")))
        || (startsWithAny(p, {"lib/", "usr/lib/", "lib64/", "usr/lib64/"}) && file.startsWith(QLatin1String("libnss_"))))
        n.add(QStringLiteral("pam"), u'/' + p);
    if (startsWithAny(p, {"usr/lib/cups/filter/", "usr/lib/cups/backend/", "usr/lib/cups/driver/", "usr/share/ppd/", "usr/share/cups/model/",
                          "usr/share/cups/drv/"})
        && !p.endsWith(u'/'))
        n.add(QStringLiteral("printer"), u'/' + p);
    if ((p.contains(QLatin1String("/sane/libsane-")) || p.startsWith(QLatin1String("etc/sane.d/"))) && regular)
        n.add(QStringLiteral("scanner"), u'/' + p);
    // setuid/setgid: helpers that run with the administrator's rights. A
    // browser's own sandbox helper (chrome-sandbox) is left alone: in a box
    // it isn't needed, the box gives it user namespaces
    if (regular && (mode & 06000) && file != QLatin1String("chrome-sandbox")) n.add(QStringLiteral("setuid"), u'/' + p);
}

// Install scripts that change the computer itself (not just the package's own files)
void noteScript(Needs &n, const QString &name, const QByteArray &text)
{
    static const QList<QPair<QRegularExpression, QString>> rules{
        {QRegularExpression(QStringLiteral("\\b(modprobe|insmod|rmmod|depmod)\\b")), QStringLiteral("kernel")},
        {QRegularExpression(QStringLiteral("\\bdkms\\s+(add|build|install|autoinstall)\\b")), QStringLiteral("kernel")},
        {QRegularExpression(QStringLiteral("\\b(update-initramfs|dracut|mkinitrd|mokutil|update-grub|grub2?-mkconfig)\\b")), QStringLiteral("kernel")},
        {QRegularExpression(QStringLiteral("\\bsysctl\\s+-w\\b")), QStringLiteral("script")},
        {QRegularExpression(QStringLiteral("\\bsetcap\\b")), QStringLiteral("setuid")}};
    int lineNo = 0;
    for (const QByteArray &raw : text.split('\n')) {
        ++lineNo;
        const QString line = QString::fromUtf8(raw).trimmed();
        if (line.isEmpty() || line.startsWith(u'#')) continue;
        for (const auto &[re, code] : rules)
            if (re.match(line).hasMatch()) n.add(code, name + u':' + QString::number(lineNo) + u' ' + line.left(80));
    }
}

// What kind of thing it is, for "the other way"
QString needsWhatFor(const PackageInfo &info, const QStringList &codes)
{
    const QString words = (info.package + u' ' + info.name + u' ' + info.summary + u' ' + info.section).toLower();
    auto has = [&](const char *w) { return QRegularExpression(QStringLiteral("\\b%1").arg(QLatin1String(w))).match(words).hasMatch(); };
    if (has("vpn") || has("wireguard") || has("openvpn") || has("ipsec")) return QStringLiteral("vpn");
    if (codes.contains(QStringLiteral("printer")) || has("printer") || has("printing")) return QStringLiteral("printer");
    if (codes.contains(QStringLiteral("scanner")) || has("scanner")) return QStringLiteral("scanner");
    if (has("nvidia") || has("amdgpu") || has("graphics driver") || has("gpu driver")) return QStringLiteral("graphics");
    if (has("virtualbox") || has("vmware") || has("qemu") || has("libvirt") || has("hypervisor") || has("virtual machine")) return QStringLiteral("virt");
    if (has("docker") || has("container")) return QStringLiteral("containers");
    if (codes.contains(QStringLiteral("kernel")) || codes.contains(QStringLiteral("firmware"))) return QStringLiteral("drivers");
    if (codes.contains(QStringLiteral("service")) || codes.contains(QStringLiteral("init"))) return QStringLiteral("server");
    return QStringLiteral("system");
}

QString metainfoId(const QByteArray &xml)
{
    static const QRegularExpression re(QStringLiteral("<id(?:\\s[^>]*)?>\\s*([^<\\s]+)\\s*</id>"));
    const auto m = re.match(QString::fromUtf8(xml.left(64 * 1024)));
    return m.hasMatch() ? m.captured(1) : QString();
}

bool isMetainfoPath(const QString &name)
{
    return (name.startsWith(QStringLiteral("usr/share/metainfo/")) || name.startsWith(QStringLiteral("usr/share/appdata/")))
        && name.endsWith(QStringLiteral(".xml")) && name.count(u'/') == 3;
}

void readDeb(PackageInfo &info, QByteArray &iconBytes, QString &iconExt)
{
    const Ran f = run(QStringLiteral("dpkg-deb"),
                      {QStringLiteral("-f"), info.path, QStringLiteral("Package"), QStringLiteral("Version"),
                       QStringLiteral("Architecture"), QStringLiteral("Installed-Size"), QStringLiteral("Depends"),
                       QStringLiteral("Pre-Depends"), QStringLiteral("Essential"), QStringLiteral("Protected"),
                       QStringLiteral("Conflicts"), QStringLiteral("Breaks"), QStringLiteral("Replaces"), QStringLiteral("Provides"),
                       QStringLiteral("Homepage"), QStringLiteral("Description"), QStringLiteral("Section")});
    if (f.status != 0) return;
    const QMap<QString, QString> c = controlFields(f.out);
    info.package = c.value(QStringLiteral("Package"));
    if (info.package.isEmpty()) return;
    info.version = c.value(QStringLiteral("Version"));
    info.arch = c.value(QStringLiteral("Architecture"));
    info.installedBytes = c.value(QStringLiteral("Installed-Size")).toLongLong() * 1024;
    info.depends = c.value(QStringLiteral("Depends"));
    info.preDepends = c.value(QStringLiteral("Pre-Depends"));
    info.conflicts = c.value(QStringLiteral("Conflicts"));
    info.breaks = c.value(QStringLiteral("Breaks"));
    info.replaces = c.value(QStringLiteral("Replaces"));
    info.provides = c.value(QStringLiteral("Provides"));
    info.essential = c.value(QStringLiteral("Essential")) == QStringLiteral("yes");
    info.protectedPackage = c.value(QStringLiteral("Protected")) == QStringLiteral("yes");
    info.homepage = c.value(QStringLiteral("Homepage"));
    info.summary = c.value(QStringLiteral("Description")).left(160);
    info.section = c.value(QStringLiteral("Section"));
    info.name = info.package;
    info.complete = true;
    Needs needs;
    QMap<QString, QByteArray> metainfos;

    // One pass through the files: app entries and the icons they may use.
    // Only regular files are read, into memory; nothing is written out but
    // the chosen icon.
    QProcess p;
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.setReadChannel(QProcess::StandardOutput);
    p.start(QStringLiteral("dpkg-deb"), {QStringLiteral("--fsys-tarfile"), info.path});
    if (!p.waitForStarted(5000)) return;
    PipeReader in(p);
    QMap<QString, QByteArray> desktops, icons;
    qint64 collected = 0;
    QString longName;
    QString wantedIcon;   // once an app entry names an absolute icon path
    while (true) {
        const QByteArray h = in.read(512);
        if (h.size() < 512) break;
        if (h.count('\0') == 512) break;   // the end
        const char *d = h.constData();
        const qint64 size = tarNumber(d + 124, 12);
        if (size < 0) break;
        const qint64 padded = (size + 511) & ~qint64(511);
        const char type = d[156];
        QString name = tarString(d, 100);
        if (memcmp(d + 257, "ustar\0", 6) == 0) {
            const QString prefix = tarString(d + 345, 155);
            if (!prefix.isEmpty()) name = prefix + u'/' + name;
        }
        if (type == 'L' || type == 'x') {   // GNU long name, or a pax header
            if (size > 64 * 1024) { if (!in.skip(padded)) break; continue; }
            const QByteArray data = in.read(padded).left(size);
            if (type == 'L') {
                longName = QString::fromUtf8(data.constData(), qstrnlen(data.constData(), data.size()));
            } else {
                int pos = 0;
                while (pos < data.size()) {
                    const int space = data.indexOf(' ', pos);
                    if (space < 0) break;
                    const int len = data.mid(pos, space - pos).toInt();
                    if (len <= 0) break;
                    const QByteArray record = data.mid(space + 1, len - (space - pos) - 2);
                    if (record.startsWith("path=")) longName = QString::fromUtf8(record.mid(5));
                    pos += len;
                }
            }
            continue;
        }
        if (!longName.isEmpty()) { name = longName; longName.clear(); }
        name = normalized(name);
        const bool regular = type == '0' || type == '\0' || type == '7';
        notePath(needs, name, quint32(tarNumber(d + 100, 8)), regular);
        bool keep = false;
        if (regular && isDesktopPath(name) && size <= kMaxDesktopBytes && desktops.size() < 64) keep = true;
        if (regular && isMetainfoPath(name) && size <= kMaxDesktopBytes && metainfos.size() < 16) keep = true;
        if (regular && (isIconCandidate(name) || name == wantedIcon) && size <= kMaxIconBytes && collected + size <= kMaxCollected) keep = true;
        if (!keep) {
            // The chips of its programs and libraries (the printer box decides by them, fits.h)
            if (regular && size >= 20 && padded >= 512 && info.elfArches.size() < 8) {
                const QByteArray head = in.read(512);
                if (head.size() != 512) break;
                const QString chip = printbox::elfChip(head.constData(), qMin<qsizetype>(size, 512));
                if (!chip.isEmpty() && !info.elfArches.contains(chip)) info.elfArches << chip;
                if (!in.skip(padded - 512)) break;
                continue;
            }
            if (!in.skip(padded)) break;
            continue;
        }
        const QByteArray data = in.read(padded).left(size);
        if (data.size() != size) break;
        if (size >= 20 && info.elfArches.size() < 8) {
            const QString chip = printbox::elfChip(data.constData(), size);
            if (!chip.isEmpty() && !info.elfArches.contains(chip)) info.elfArches << chip;
        }
        if (isMetainfoPath(name)) {
            metainfos.insert(name, data);
        } else if (isDesktopPath(name)) {
            desktops.insert(name, data);
            if (wantedIcon.isEmpty()) {
                const QString icon = desktopEntry(data).value(QStringLiteral("Icon"));
                if (icon.startsWith(u'/')) wantedIcon = normalized(icon);
            }
        } else {
            icons.insert(name, data);
            collected += size;
        }
    }
    p.kill();
    p.waitForFinished(2000);

    for (const QByteArray &xml : std::as_const(metainfos)) {
        const QString id = metainfoId(xml);
        if (!id.isEmpty() && !info.metainfoIds.contains(id)) info.metainfoIds << id;
    }
    for (auto it = desktops.cbegin(); it != desktops.cend(); ++it) {
        const QHash<QString, QString> kv = desktopEntry(it.value());
        if (kv.value(QStringLiteral("NoDisplay")) == QStringLiteral("true")) continue;
        QString id = it.key().mid(QStringLiteral("usr/share/applications/").size());
        id.chop(8);
        info.desktopIds << id.replace(u'/', u'-');
    }
    // Its install scripts (they would run inside the box as its administrator)
    for (const char *script : {"preinst", "postinst", "prerm", "postrm", "config"}) {
        const Ran s = run(QStringLiteral("dpkg-deb"), {QStringLiteral("--info"), info.path, QLatin1String(script)});
        if (s.status == 0 && s.out.size() < 1024 * 1024) noteScript(needs, QLatin1String(script), s.out);
    }
    info.needs = needs.codes;
    info.needsDetails = needs.details;
    if (!needs.codes.isEmpty()) info.needsWhat = needsWhatFor(info, needs.codes);

    // The first app entry people would see (the package's own before others: "Foot", not "Foot Server")
    for (const QString &path : ownFirst(desktops.keys(), info.package)) {
        const auto it = desktops.constFind(path);
        const QHash<QString, QString> kv = desktopEntry(it.value());
        if (kv.value(QStringLiteral("Type"), QStringLiteral("Application")) != QStringLiteral("Application")) continue;
        if (kv.value(QStringLiteral("NoDisplay")) == QStringLiteral("true") || kv.value(QStringLiteral("Hidden")) == QStringLiteral("true")) continue;
        const QString name = localized(kv, QStringLiteral("Name"));
        if (name.isEmpty()) continue;
        info.name = name;
        info.hasApp = true;
        QString id = it.key().mid(QStringLiteral("usr/share/applications/").size());
        id.chop(8);   // ".desktop"
        info.appId = id.replace(u'/', u'-');
        for (const QString &candidate : iconPaths(kv.value(QStringLiteral("Icon")))) {
            if (!icons.contains(candidate)) continue;
            iconBytes = icons.value(candidate);
            iconExt = candidate.endsWith(QStringLiteral(".svg")) ? QStringLiteral("svg") : QStringLiteral("png");
            break;
        }
        break;
    }
}

void readOther(PackageInfo &info)
{
    const QFileInfo fi(info.path);
    QString version;
    info.name = guessAppName(fi.fileName(), &version);
    info.version = version;
    if (info.kind == QStringLiteral("flatpak")) {
        // A reference file says its app's title
        QFile f(info.path);
        if (fi.size() < 64 * 1024 && f.open(QIODevice::ReadOnly)) {
            const QByteArray text = f.readAll();
            if (text.contains("[Flatpak Ref]")) {
                for (const QByteArray &raw : text.split('\n')) {
                    const QString line = QString::fromUtf8(raw).trimmed();
                    if (line.startsWith(QStringLiteral("Title="))) info.name = line.mid(6).trimmed();
                }
            }
        }
    }
    info.appId = QStringLiteral("zirah-app-") + appIdPart(info.name);
    info.complete = info.kind == QStringLiteral("appimage");
    info.hasApp = info.kind == QStringLiteral("appimage");
}

// ---- reading an RPM package -----------------------------------------------------------
// Its header, by hand (Zirah has no rpm tools): the lead (96 bytes), the
// signature header (padded to 8 bytes), then the main header. Each header:
// magic 8e ad e8 01, 4 reserved bytes, the entry count and the data size
// (big-endian), the entries (tag, type, offset, count), then the data.
struct RpmHeader
{
    QHash<quint32, QPair<quint32, QByteArray>> tags;   // tag -> (type, bytes from its offset to the end of the data)
    QHash<quint32, quint32> counts;

    QString string(quint32 tag) const
    {
        const auto it = tags.constFind(tag);
        if (it == tags.cend()) return {};
        const QByteArray &b = it->second;
        return QString::fromUtf8(b.constData(), qstrnlen(b.constData(), b.size()));
    }
    QStringList strings(quint32 tag) const
    {
        QStringList out;
        const auto it = tags.constFind(tag);
        if (it == tags.cend()) return out;
        const QByteArray &b = it->second;
        int pos = 0;
        for (quint32 i = 0; i < counts.value(tag) && pos < b.size() && out.size() < 200000; ++i) {
            const int end = b.indexOf('\0', pos);
            if (end < 0) break;
            out << QString::fromUtf8(b.constData() + pos, end - pos);
            pos = end + 1;
        }
        return out;
    }
    QList<quint32> numbers(quint32 tag) const
    {
        QList<quint32> out;
        const auto it = tags.constFind(tag);
        if (it == tags.cend()) return out;
        const QByteArray &b = it->second;
        const int width = it->first == 3 ? 2 : it->first == 4 ? 4 : 0;
        if (!width) return out;
        for (quint32 i = 0; i < counts.value(tag) && int((i + 1) * width) <= b.size(); ++i) {
            const uchar *p = reinterpret_cast<const uchar *>(b.constData()) + i * width;
            out << (width == 2 ? quint32((p[0] << 8) | p[1]) : quint32((p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]));
        }
        return out;
    }
};

quint32 be32(const uchar *p) { return quint32((p[0] << 24) | (p[1] << 16) | (p[2] << 8) | p[3]); }

// Reads one header at the file's position; false when it isn't one
bool readRpmHeader(QFile &f, RpmHeader *out)
{
    const QByteArray head = f.read(16);
    if (head.size() != 16 || !head.startsWith("\x8e\xad\xe8\x01")) return false;
    const uchar *h = reinterpret_cast<const uchar *>(head.constData());
    const quint32 count = be32(h + 8), dataSize = be32(h + 12);
    if (count > 100000 || dataSize > 64u * 1024 * 1024) return false;
    const QByteArray index = f.read(qint64(count) * 16);
    const QByteArray data = f.read(dataSize);
    if (index.size() != int(count * 16) || data.size() != int(dataSize)) return false;
    if (!out) return true;
    for (quint32 i = 0; i < count; ++i) {
        const uchar *e = reinterpret_cast<const uchar *>(index.constData()) + i * 16;
        const quint32 tag = be32(e), type = be32(e + 4), offset = be32(e + 8), n = be32(e + 12);
        if (offset >= dataSize) continue;
        out->tags.insert(tag, {type, data.mid(offset)});
        out->counts.insert(tag, n);
    }
    return true;
}

void readRpm(PackageInfo &info, QByteArray &iconBytes, QString &iconExt)
{
    QFile f(info.path);
    if (!f.open(QIODevice::ReadOnly) || f.read(96).size() != 96) return;
    RpmHeader sig, h;
    const qint64 sigStart = f.pos();
    if (!readRpmHeader(f, &sig)) return;
    const qint64 sigLen = f.pos() - sigStart;
    if (sigLen % 8) f.seek(f.pos() + (8 - sigLen % 8));
    if (!readRpmHeader(f, &h)) return;
    enum : quint32 { Name = 1000, Version = 1001, Release = 1002, Summary = 1004, Size = 1009, Group = 1016, Url = 1020, Arch = 1022,
                     PreIn = 1023, PostIn = 1024, PreUn = 1025, PostUn = 1026, OldFileNames = 1027, FileModes = 1030,
                     RequireName = 1049, DirIndexes = 1116, BaseNames = 1117, DirNames = 1118, PreTrans = 1151, PostTrans = 1152,
                     LongSize = 5009 };
    info.package = h.string(Name);
    if (info.package.isEmpty()) return;
    info.version = h.string(Version);
    const QString release = h.string(Release);
    info.arch = h.string(Arch);
    info.summary = h.string(Summary).left(160);
    info.section = h.string(Group);
    info.homepage = h.string(Url);
    const QList<quint32> size = h.numbers(Size);
    info.installedBytes = size.isEmpty() ? 0 : qint64(size.first());
    info.depends = h.strings(RequireName).join(QStringLiteral(", "));
    info.name = info.package;
    info.complete = true;
    Q_UNUSED(release)
    Q_UNUSED(LongSize)

    // Its files and their modes
    QStringList files = h.strings(OldFileNames);
    if (files.isEmpty()) {
        const QStringList base = h.strings(BaseNames), dirs = h.strings(DirNames);
        const QList<quint32> at = h.numbers(DirIndexes);
        for (int i = 0; i < base.size() && i < at.size(); ++i)
            if (int(at.at(i)) < dirs.size()) files << dirs.at(int(at.at(i))) + base.at(i);
    }
    const QList<quint32> modes = h.numbers(FileModes);
    Needs needs;
    for (int i = 0; i < files.size(); ++i) {
        const quint32 mode = i < modes.size() ? modes.at(i) : 0;
        const bool regular = (mode & 0170000) == 0100000;
        notePath(needs, normalized(files.at(i)), mode, regular);
    }
    for (const auto &[tag, name] : {QPair<quint32, const char *>{PreIn, "%pre"}, {PostIn, "%post"}, {PreUn, "%preun"},
                                    {PostUn, "%postun"}, {PreTrans, "%pretrans"}, {PostTrans, "%posttrans"}})
        noteScript(needs, QLatin1String(name), h.string(tag).toUtf8());
    for (const QString &req : h.strings(RequireName))
        if (req == QLatin1String("dkms") || req.startsWith(QLatin1String("kmod(")) || req.startsWith(QLatin1String("kernel-devel")))
            needs.add(QStringLiteral("kernel"), QStringLiteral("needs ") + req);
    info.needs = needs.codes;
    info.needsDetails = needs.details;
    if (!needs.codes.isEmpty()) info.needsWhat = needsWhatFor(info, needs.codes);

#ifdef ZIRAH_HAVE_ARCHIVE
    // The app's entry and icon from the payload (a cpio archive, compressed;
    // libarchive's rpm filter skips the headers)
    archive *a = archive_read_new();
    archive_read_support_filter_all(a);
    archive_read_support_format_cpio(a);
    archive_read_support_format_empty(a);
    QMap<QString, QByteArray> desktops, icons;
    qint64 collected = 0;
    if (archive_read_open_filename(a, QFile::encodeName(info.path).constData(), 1 << 16) == ARCHIVE_OK) {
        QElapsedTimer timer;
        timer.start();
        archive_entry *e = nullptr;
        while (archive_read_next_header(a, &e) == ARCHIVE_OK && !timer.hasExpired(kReadLimitMs)) {
            const QString name = normalized(QString::fromUtf8(archive_entry_pathname(e)));
            const qint64 sz = archive_entry_size(e);
            const bool regular = archive_entry_filetype(e) == AE_IFREG;
            const bool wanted = regular
                             && ((isDesktopPath(name) && sz <= kMaxDesktopBytes && desktops.size() < 64)
                                 || ((isIconCandidate(name) || isMetainfoPath(name)) && sz <= kMaxIconBytes && collected + sz <= kMaxCollected));
            if (!wanted) { archive_read_data_skip(a); continue; }
            QByteArray data(int(sz), Qt::Uninitialized);
            if (archive_read_data(a, data.data(), size_t(sz)) != sz) break;
            if (isDesktopPath(name)) desktops.insert(name, data);
            else if (isMetainfoPath(name)) { const QString id = metainfoId(data); if (!id.isEmpty()) info.metainfoIds << id; }
            else { icons.insert(name, data); collected += sz; }
        }
    }
    archive_read_free(a);
    for (const QString &path : ownFirst(desktops.keys(), info.package)) {
        const auto it = desktops.constFind(path);
        const QHash<QString, QString> kv = desktopEntry(it.value());
        if (kv.value(QStringLiteral("Type"), QStringLiteral("Application")) != QStringLiteral("Application")) continue;
        if (kv.value(QStringLiteral("NoDisplay")) == QStringLiteral("true") || kv.value(QStringLiteral("Hidden")) == QStringLiteral("true")) continue;
        const QString name = localized(kv, QStringLiteral("Name"));
        if (name.isEmpty()) continue;
        QString id = it.key().mid(QStringLiteral("usr/share/applications/").size());
        id.chop(8);
        info.desktopIds << id.replace(u'/', u'-');
        if (info.hasApp) continue;
        info.name = name;
        info.hasApp = true;
        info.appId = info.desktopIds.last();
        for (const QString &candidate : iconPaths(kv.value(QStringLiteral("Icon")))) {
            if (!icons.contains(candidate)) continue;
            iconBytes = icons.value(candidate);
            iconExt = candidate.endsWith(QStringLiteral(".svg")) ? QStringLiteral("svg") : QStringLiteral("png");
            break;
        }
    }
#else
    Q_UNUSED(iconBytes)
    Q_UNUSED(iconExt)
#endif
    if (!info.hasApp) {
        // No entry read: the package's own name, as people would write it
        QString version;
        const QString guessed = guessAppName(info.package, &version);
        if (!guessed.isEmpty()) info.name = guessed;
    }
}
// A Windows program: what peinfo reads (no signature check here: Files lists
// these; check() does the whole file)
void readWindows(PackageInfo &info, QByteArray &iconBytes, QString &iconExt)
{
    const peinfo::Facts f = peinfo::read(info.path, peinfo::Check::Quick);
    info.name = f.name;
    info.version = f.versionText;
    info.publisher = f.publisher;
    info.summary = f.version.description;
    info.arch = f.arch;
    info.windows = f.toMap();
    info.complete = !f.kind.isEmpty();
    info.hasApp = f.verdict == QLatin1String("ok");
    info.appId = QStringLiteral("zirah-windows-") + appIdPart(info.name);
    if (!f.icon.isNull()) {
        QBuffer buf(&iconBytes);
        buf.open(QIODevice::WriteOnly);
        QImageWriter w(&buf, "png");
        w.setQuality(50);
        if (w.write(f.icon)) iconExt = QStringLiteral("png");
        else iconBytes.clear();
    }
}

// ---- checks ----------------------------------------------------------------------------
QString hostArch()
{
    static const QString arch = [] {
        const Ran r = run(QStringLiteral("dpkg"), {QStringLiteral("--print-architecture")});
        return QString::fromUtf8(r.out).trimmed();
    }();
    return arch;
}

QString computerKind(const QString &arch)
{
    if (arch == QStringLiteral("amd64") || arch == QStringLiteral("x86_64")) return tr("Intel and AMD computers");
    if (arch == QStringLiteral("arm64") || arch == QStringLiteral("aarch64")) return tr("ARM computers");
    if (arch == QStringLiteral("i386")) return tr("older 32-bit PCs");
    if (arch == QStringLiteral("armhf") || arch == QStringLiteral("arm")) return tr("32-bit ARM boards");
    return tr("another kind of computer");
}

// The CPU an ELF program is built for, in dpkg's words
QString elfArch(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray h = f.read(20);
    if (h.size() < 20) return {};
    const bool little = h.at(5) == 1;
    const quint16 machine = little ? quint16(quint8(h.at(18)) | (quint8(h.at(19)) << 8)) : quint16((quint8(h.at(18)) << 8) | quint8(h.at(19)));
    switch (machine) {
    case 0x3E: return QStringLiteral("amd64");
    case 0xB7: return QStringLiteral("arm64");
    case 0x03: return QStringLiteral("i386");
    case 0x28: return QStringLiteral("armhf");
    default: return QStringLiteral("unknown");
    }
}

QString hostElfArch()
{
    const QString cpu = QSysInfo::currentCpuArchitecture();
    if (cpu == QStringLiteral("x86_64")) return QStringLiteral("amd64");
    if (cpu == QStringLiteral("arm64")) return QStringLiteral("arm64");
    if (cpu == QStringLiteral("i386")) return QStringLiteral("i386");
    if (cpu == QStringLiteral("arm")) return QStringLiteral("armhf");
    return cpu;
}

// Why a package that needs the system itself can't go in, in plain words
QString needsSentence(const QStringList &c)
{
    QStringList parts;
    if (c.contains(QStringLiteral("kernel"))) parts << tr("its own driver for the system’s core");
    if (c.contains(QStringLiteral("firmware"))) parts << tr("firmware for the computer’s devices");
    if (c.contains(QStringLiteral("printer"))) parts << tr("a printer driver");
    if (c.contains(QStringLiteral("scanner"))) parts << tr("a scanner driver");
    if (c.contains(QStringLiteral("service")) || c.contains(QStringLiteral("init"))) parts << tr("a service that runs as the administrator");
    if (c.contains(QStringLiteral("setuid"))) parts << tr("a helper that runs with the administrator’s rights");
    if (c.contains(QStringLiteral("pam"))) parts << tr("a piece of how people sign in");
    if (c.contains(QStringLiteral("script"))) parts << tr("setup steps that change the system itself");
    if (parts.isEmpty()) return {};
    QString joined = parts.first();
    for (int i = 1; i < parts.size(); ++i) joined += (i == parts.size() - 1 ? tr(", and ") : QStringLiteral(", ")) + parts.at(i);
    return tr("It adds %1.").arg(joined);
}

void refuseForSystem(PackageInfo &info)
{
    const bool driver = info.needs.contains(QStringLiteral("kernel")) || info.needs.contains(QStringLiteral("firmware"))
                     || info.needs.contains(QStringLiteral("printer")) || info.needs.contains(QStringLiteral("scanner"));
    info.reason = needsSentence(info.needs) + u' '
                + (driver ? tr("Zirah’s system is sealed, so nothing can be added to it, and a Linux box can’t hold a driver.")
                          : tr("Zirah’s system is sealed, so nothing can be added to it, and inside a Linux box it wouldn’t reach the rest of the computer."));
    info.details = info.needsDetails.join(QStringLiteral(", "));
}

// A Debian package goes into the person's Debian apps box (Debian 13, like
// Zirah, for this computer's chip); apt there fetches what it needs
void checkDeb(PackageInfo &info)
{
    info.box = QStringLiteral("debian");
    info.forMe = true;
    if (!info.complete) {
        info.reason = tr("This software package is damaged, so it can’t be installed.");
        return;
    }
    const QString name = info.name;
    const QString host = hostArch();
    // A maker's printer or scanner driver (no driver for the system's core in it): into the
    // printer box (src/printbox), the computer's, for everyone, with an administrator's
    // password. One made for another chip is said so before anything goes in (the board's P6:
    // FEX isn't tried for drivers)
    const bool printDriver = (info.needs.contains(QStringLiteral("printer")) || info.needs.contains(QStringLiteral("scanner")))
                             && !info.needs.contains(QStringLiteral("kernel")) && !info.needs.contains(QStringLiteral("firmware"))
                             && !info.essential && !info.protectedPackage;
    if (printDriver && !host.isEmpty()) {
        info.box = QStringLiteral("printer");
        info.forMe = false;
        info.forEveryone = true;
        info.printBlock = printbox::chipBlock(info.arch, info.elfArches, host);
        const bool scanner = !info.needs.contains(QStringLiteral("printer"));
        if (info.printBlock == QStringLiteral("intel"))
            info.reason = scanner ? tr("%1 is made only for Intel and AMD PCs, and this computer is ARM. Scanner drivers can’t be translated, so it can’t work here, even in the printer box.").arg(name)
                                  : tr("%1 is made only for Intel and AMD PCs, and this computer is ARM. Printer drivers can’t be translated, so it can’t work here, even in the printer box.").arg(name);
        else if (info.printBlock == QStringLiteral("arm"))
            info.reason = tr("%1 is made only for ARM computers, and this one is Intel or AMD, so it can’t work here, even in the printer box.").arg(name);
        else if (!info.printBlock.isEmpty())
            info.reason = tr("%1 is made for %2, so it can’t run on this computer.").arg(name, computerKind(info.arch));
        if (!info.printBlock.isEmpty()) {
            info.details = tr("made for %1; this computer is %2").arg(info.elfArches.isEmpty() ? info.arch : info.elfArches.join(QStringLiteral(", ")), host);
            return;
        }
        info.canInstall = true;
        return;
    }
    if (info.arch != QStringLiteral("all") && !host.isEmpty() && info.arch != host) {
        info.reason = tr("%1 is made for %2, so it can’t run on this computer.").arg(name, computerKind(info.arch));
        info.details = tr("made for %1; this computer is %2").arg(info.arch, host);
        return;
    }
    if (info.essential || info.protectedPackage) {
        info.reason = tr("%1 would replace part of Debian itself, so it can’t be installed.").arg(name);
        return;
    }
    if (!info.needs.isEmpty()) {
        refuseForSystem(info);
        return;
    }
    info.canInstall = true;
}

// An RPM package goes into the person's Fedora box
void checkRpm(PackageInfo &info)
{
    info.box = QStringLiteral("fedora");
    info.forMe = true;
    if (!info.complete) {
        info.reason = tr("This software package is damaged, so it can’t be installed.");
        return;
    }
    const QString host = hostElfArch() == QStringLiteral("amd64") ? QStringLiteral("x86_64")
                       : hostElfArch() == QStringLiteral("arm64") ? QStringLiteral("aarch64") : hostElfArch();
    if (info.arch != QStringLiteral("noarch") && !info.arch.isEmpty() && info.arch != host) {
        info.reason = tr("%1 is made for %2, so it can’t run on this computer.").arg(info.name, computerKind(info.arch));
        info.details = tr("made for %1; this computer is %2").arg(info.arch, host);
        return;
    }
    if (!info.needs.isEmpty()) {
        refuseForSystem(info);
        return;
    }
    info.canInstall = true;
}

// A single-file app runs inside the Debian apps box too, with the same walls
void checkAppImage(PackageInfo &info)
{
    info.box = QStringLiteral("debian");
    info.forMe = true;
    const QString made = elfArch(info.path), host = hostElfArch();
    if (made != host) {
        info.reason = tr("%1 is made for %2, so it can’t run on this computer.").arg(info.name, computerKind(made));
        info.details = tr("made for %1; this computer is %2").arg(made, host);
        return;
    }
    info.canInstall = true;
}
}   // namespace

// ---- public ---------------------------------------------------------------------------
QString packageSizeText(qint64 bytes)
{
    const bool decimal = (bytes >= 1'000'000 && bytes < 10'000'000) || (bytes >= 1'000'000'000 && bytes < 10'000'000'000);
    return QLocale().formattedDataSize(bytes, decimal ? 1 : 0, QLocale::DataSizeSIFormat);
}

QString userAppsFolder() { return QDir::homePath() + QStringLiteral("/Applications"); }

QString userEntriesFolder()
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) + QStringLiteral("/applications");
}

QString appIdPart(const QString &name)
{
    QString id;
    for (const QChar c : name.toLower()) {
        if ((c >= u'a' && c <= u'z') || (c >= u'0' && c <= u'9')) id += c;
        else if (!id.endsWith(u'-') && !id.isEmpty()) id += u'-';
    }
    while (id.endsWith(u'-')) id.chop(1);
    return id.isEmpty() ? QStringLiteral("app") : id;
}

QVariantMap PackageInfo::toMap() const
{
    return {{QStringLiteral("path"), path}, {QStringLiteral("kind"), kind}, {QStringLiteral("name"), name},
            {QStringLiteral("version"), version.section(u':', -1).section(u'-', 0, 0)},
            {QStringLiteral("package"), package}, {QStringLiteral("appId"), appId},
            {QStringLiteral("icon"), iconPath.isEmpty() ? QString() : QStringLiteral("file://") + iconPath},
            {QStringLiteral("size"), sizeBytes}, {QStringLiteral("sizeText"), packageSizeText(sizeBytes)},
            {QStringLiteral("complete"), complete}, {QStringLiteral("hasApp"), hasApp},
            {QStringLiteral("canInstall"), canInstall}, {QStringLiteral("forMe"), forMe},
            {QStringLiteral("forEveryone"), forEveryone}, {QStringLiteral("reason"), reason},
            {QStringLiteral("details"), details}, {QStringLiteral("note"), note},
            {QStringLiteral("installedVersion"), installedVersion}, {QStringLiteral("missingDeps"), missingDeps},
            {QStringLiteral("arch"), arch}, {QStringLiteral("homepage"), homepage}, {QStringLiteral("summary"), summary},
            {QStringLiteral("desktopIds"), desktopIds}, {QStringLiteral("metainfoIds"), metainfoIds},
            {QStringLiteral("needs"), needs}, {QStringLiteral("needsWhat"), needsWhat}, {QStringLiteral("needsDetails"), needsDetails},
            {QStringLiteral("box"), box}, {QStringLiteral("installedSize"), installedBytes},
            {QStringLiteral("elfArches"), elfArches}, {QStringLiteral("printBlock"), printBlock},
            {QStringLiteral("publisher"), publisher}, {QStringLiteral("windows"), windows},
            {QStringLiteral("installedSizeText"), installedBytes > 0 ? packageSizeText(installedBytes) : QString()}};
}

QJsonObject PackageInfo::toJson() const
{
    return {{QStringLiteral("path"), path}, {QStringLiteral("kind"), kind}, {QStringLiteral("name"), name},
            {QStringLiteral("version"), version}, {QStringLiteral("package"), package}, {QStringLiteral("arch"), arch},
            {QStringLiteral("appId"), appId}, {QStringLiteral("icon"), iconPath},
            {QStringLiteral("sizeBytes"), double(sizeBytes)}, {QStringLiteral("installedBytes"), double(installedBytes)},
            {QStringLiteral("complete"), complete}, {QStringLiteral("hasApp"), hasApp},
            {QStringLiteral("depends"), depends}, {QStringLiteral("preDepends"), preDepends},
            {QStringLiteral("conflicts"), conflicts}, {QStringLiteral("breaks"), breaks},
            {QStringLiteral("replaces"), replaces}, {QStringLiteral("provides"), provides},
            {QStringLiteral("essential"), essential}, {QStringLiteral("protected"), protectedPackage},
            {QStringLiteral("checked"), checked}, {QStringLiteral("canInstall"), canInstall},
            {QStringLiteral("forMe"), forMe}, {QStringLiteral("forEveryone"), forEveryone},
            {QStringLiteral("reason"), reason}, {QStringLiteral("details"), details}, {QStringLiteral("note"), note},
            {QStringLiteral("installedVersion"), installedVersion},
            {QStringLiteral("missingDeps"), QJsonArray::fromStringList(missingDeps)}, {QStringLiteral("sha256"), sha256},
            {QStringLiteral("format"), 3}, {QStringLiteral("homepage"), homepage}, {QStringLiteral("summary"), summary},
            {QStringLiteral("section"), section}, {QStringLiteral("desktopIds"), QJsonArray::fromStringList(desktopIds)},
            {QStringLiteral("metainfoIds"), QJsonArray::fromStringList(metainfoIds)}, {QStringLiteral("needs"), QJsonArray::fromStringList(needs)},
            {QStringLiteral("needsWhat"), needsWhat}, {QStringLiteral("needsDetails"), QJsonArray::fromStringList(needsDetails)},
            {QStringLiteral("box"), box}, {QStringLiteral("publisher"), publisher},
            {QStringLiteral("elfArches"), QJsonArray::fromStringList(elfArches)},
            {QStringLiteral("windows"), QJsonObject::fromVariantMap(windows)}};
}

PackageInfo PackageInfo::fromJson(const QJsonObject &o)
{
    PackageInfo i;
    i.kind = o.value(QStringLiteral("kind")).toString();
    i.name = o.value(QStringLiteral("name")).toString();
    i.version = o.value(QStringLiteral("version")).toString();
    i.package = o.value(QStringLiteral("package")).toString();
    i.arch = o.value(QStringLiteral("arch")).toString();
    i.appId = o.value(QStringLiteral("appId")).toString();
    i.iconPath = o.value(QStringLiteral("icon")).toString();
    i.installedBytes = qint64(o.value(QStringLiteral("installedBytes")).toDouble());
    i.complete = o.value(QStringLiteral("complete")).toBool();
    i.hasApp = o.value(QStringLiteral("hasApp")).toBool();
    i.depends = o.value(QStringLiteral("depends")).toString();
    i.preDepends = o.value(QStringLiteral("preDepends")).toString();
    i.conflicts = o.value(QStringLiteral("conflicts")).toString();
    i.breaks = o.value(QStringLiteral("breaks")).toString();
    i.replaces = o.value(QStringLiteral("replaces")).toString();
    i.provides = o.value(QStringLiteral("provides")).toString();
    i.essential = o.value(QStringLiteral("essential")).toBool();
    i.protectedPackage = o.value(QStringLiteral("protected")).toBool();
    i.homepage = o.value(QStringLiteral("homepage")).toString();
    i.summary = o.value(QStringLiteral("summary")).toString();
    i.section = o.value(QStringLiteral("section")).toString();
    auto list = [&](const char *key) {
        QStringList out;
        for (const auto &v : o.value(QLatin1String(key)).toArray()) out << v.toString();
        return out;
    };
    i.desktopIds = list("desktopIds");
    i.metainfoIds = list("metainfoIds");
    i.needs = list("needs");
    i.needsWhat = o.value(QStringLiteral("needsWhat")).toString();
    i.needsDetails = list("needsDetails");
    i.elfArches = list("elfArches");
    i.publisher = o.value(QStringLiteral("publisher")).toString();
    i.windows = o.value(QStringLiteral("windows")).toObject().toVariantMap();
    return i;
}

namespace
{
// From memory or ~/.cache; false when this file (as it is now) hasn't been read
bool lookUp(const QFileInfo &fi, const QString &key, PackageInfo &out)
{
    {
        QMutexLocker lock(&s_lock);
        if (s_memory.contains(key)) {
            out = s_memory.value(key);
            return true;
        }
    }
    PackageInfo disk = fromDisk(key);
    if (disk.kind.isEmpty()) return false;
    disk.path = fi.absoluteFilePath();
    disk.sizeBytes = fi.size();
    QMutexLocker lock(&s_lock);
    s_memory.insert(key, disk);
    out = disk;
    return true;
}
}   // namespace

PackageInfo cachedPackageInfo(const QString &path)
{
    const QFileInfo fi(path);
    PackageInfo info;
    if (lookUp(fi, cacheKey(fi), info)) return info;
    info.path = fi.absoluteFilePath();
    info.sizeBytes = fi.size();
    info.kind = packageKind(path);
    QString version;
    info.name = guessAppName(fi.fileName(), &version);
    info.version = version;
    return info;
}

PackageInfo readPackageInfo(const QString &path)
{
    const QFileInfo fi(path);
    const QString key = cacheKey(fi);
    PackageInfo info;
    if (lookUp(fi, key, info)) return info;

    info.path = fi.absoluteFilePath();
    info.sizeBytes = fi.size();
    info.kind = packageKind(path);
    QByteArray icon;
    QString iconExt;
    if (info.kind == QStringLiteral("rpm")) {
        readRpm(info, icon, iconExt);
        if (!info.complete) {
            QString version;
            info.name = guessAppName(fi.fileName(), &version);
            info.version = version;
        }
    } else if (info.kind == QStringLiteral("deb")) {
        readDeb(info, icon, iconExt);
        if (!info.complete) {   // unreadable: fall back to the file's name
            QString version;
            info.name = guessAppName(fi.fileName(), &version);
            info.version = version;
        }
    } else if (info.kind == QStringLiteral("windows")) {
        readWindows(info, icon, iconExt);
        if (!info.complete) {
            QString version;
            info.name = guessAppName(fi.fileName(), &version);
            info.version = version;
        }
    } else if (!info.kind.isEmpty()) {
        readOther(info);
    } else {
        info.name = fi.completeBaseName();
        return info;
    }
    // Only finished reads are kept, so a package still downloading is read again later
    if ((info.kind != QStringLiteral("deb") && info.kind != QStringLiteral("rpm") && info.kind != QStringLiteral("windows")) || info.complete) {
        toDisk(key, info, icon, iconExt);
        QMutexLocker lock(&s_lock);
        s_memory.insert(key, info);
    }
    return info;
}

PackageInfo checkPackage(const QString &path)
{
    PackageInfo info = readPackageInfo(path);
    info.checked = true;
    if (info.kind == QStringLiteral("deb")) {
        checkDeb(info);
    } else if (info.kind == QStringLiteral("rpm")) {
        checkRpm(info);
    } else if (info.kind == QStringLiteral("appimage")) {
        checkAppImage(info);
    } else if (info.kind == QStringLiteral("flatpak") && !QStandardPaths::findExecutable(QStringLiteral("flatpak")).isEmpty()) {
        info.forMe = true;
        info.canInstall = true;
    } else if (info.kind == QStringLiteral("windows")) {
        // The whole file now: its signature, and the verdict with it
        const peinfo::Facts f = peinfo::read(path, peinfo::Check::Signature);
        info.windows = f.toMap();
        if (!f.name.isEmpty()) info.name = f.name;
        if (!f.publisher.isEmpty()) info.publisher = f.publisher;
        info.box = QStringLiteral("windows");
        info.forMe = true;
        info.canInstall = f.verdict == QLatin1String("ok");
        info.reason = f.why;
        // The other way for what can't go in: drivers (Control Panel › Hardware), store packages (Zirah Store)
        info.needsWhat = f.refusal == QLatin1String("driver") ? QStringLiteral("drivers")
                       : f.refusal == QLatin1String("msix") ? QStringLiteral("store") : QString();
    } else if (!info.kind.isEmpty()) {
        info.reason = tr("Zirah can’t install this kind of software package yet.");
    } else {
        info.reason = tr("This file isn’t a software package.");
    }
    if (info.kind != QStringLiteral("flatpak") && info.canInstall) {
        QFile f(path);
        QCryptographicHash hash(QCryptographicHash::Sha256);
        if (f.open(QIODevice::ReadOnly) && hash.addData(&f)) info.sha256 = QString::fromLatin1(hash.result().toHex());
    }
    return info;
}
}   // namespace zirah
