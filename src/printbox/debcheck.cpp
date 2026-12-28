#include "debcheck.h"
#include "fits.h"
#include "makers.h"

#include <QElapsedTimer>
#include <QHash>
#include <QProcess>

namespace printbox
{
namespace
{
constexpr int kTimeoutMs = 60000;

// dpkg-deb's output as it comes, in 512-byte tar blocks
class Pipe
{
  public:
    explicit Pipe(QProcess &p) : m_p(p) { m_timer.start(); }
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
        if (m_timer.hasExpired(kTimeoutMs)) return false;
        if (m_p.bytesAvailable() == 0 && !m_p.waitForReadyRead(5000)) return false;
        m_buf += m_p.readAll();
        return true;
    }
    void compact()
    {
        if (m_pos > (1 << 20)) {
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
    if (quint8(p[0]) & 0x80) {   // base-256
        qint64 v = 0;
        for (int i = 1; i < len; ++i) v = (v << 8) | quint8(p[i]);
        return v;
    }
    qint64 v = 0;
    for (int i = 0; i < len && p[i]; ++i) {
        if (p[i] == ' ') continue;
        if (p[i] < '0' || p[i] > '7') break;
        v = v * 8 + (p[i] - '0');
    }
    return v;
}
QString tarString(const char *p, int len) { return QString::fromUtf8(p, qstrnlen(p, len)); }

QString clean(QString name)
{
    while (name.startsWith(QLatin1String("./"))) name.remove(0, 2);
    while (name.startsWith(u'/')) name.remove(0, 1);
    return name;
}

bool startsWithAny(const QString &p, std::initializer_list<const char *> prefixes)
{
    for (const char *x : prefixes)
        if (p.startsWith(QLatin1String(x))) return true;
    return false;
}

QHash<QString, QString> controlFields(const QByteArray &text)
{
    QHash<QString, QString> fields;
    QString last;
    for (const QString &line : QString::fromUtf8(text).split(u'\n')) {
        if (line.startsWith(u' ') || line.startsWith(u'\t')) {
            if (!last.isEmpty() && last != QLatin1String("Description")) fields[last] += u' ' + line.trimmed();
            continue;
        }
        const qsizetype colon = line.indexOf(u':');
        if (colon <= 0) continue;
        last = line.left(colon).trimmed();
        fields.insert(last, line.mid(colon + 1).trimmed());
    }
    return fields;
}
}   // namespace

DebFacts readDeb(const QString &path, const std::function<void(QProcess &)> &prepare)
{
    DebFacts d;
    {
        QProcess p;
        if (prepare) prepare(p);
        p.start(QStringLiteral("dpkg-deb"), {QStringLiteral("--field"), path});
        if (!p.waitForFinished(kTimeoutMs) || p.exitStatus() != QProcess::NormalExit || p.exitCode() != 0) {
            d.error = QString::fromUtf8(p.readAllStandardError()).trimmed().section(u'\n', 0, 0);
            if (d.error.isEmpty()) d.error = QStringLiteral("not a Debian package");
            return d;
        }
        const QHash<QString, QString> f = controlFields(p.readAllStandardOutput().left(256 * 1024));
        d.package = f.value(QStringLiteral("Package"));
        d.version = f.value(QStringLiteral("Version"));
        d.arch = f.value(QStringLiteral("Architecture"));
        d.maintainer = f.value(QStringLiteral("Maintainer"));
        d.summary = f.value(QStringLiteral("Description")).left(200);
        d.homepage = f.value(QStringLiteral("Homepage"));
        d.depends = f.value(QStringLiteral("Depends"));
        d.installedKB = f.value(QStringLiteral("Installed-Size")).toLongLong();
        if (d.package.isEmpty() || d.arch.isEmpty()) {
            d.error = QStringLiteral("its control file has no name or architecture");
            return d;
        }
    }
    // One pass through its files: names, kinds, and the first bytes of each regular file
    QProcess p;
    if (prepare) prepare(p);
    p.setProcessChannelMode(QProcess::SeparateChannels);
    p.setReadChannel(QProcess::StandardOutput);
    p.start(QStringLiteral("dpkg-deb"), {QStringLiteral("--fsys-tarfile"), path});
    if (!p.waitForStarted(5000)) {
        d.error = QStringLiteral("dpkg-deb didn't start");
        return d;
    }
    Pipe in(p);
    QString longName;
    int files = 0;
    bool ended = false;
    while (files < 200000) {
        const QByteArray h = in.read(512);
        if (h.size() < 512) break;
        if (h.count('\0') == 512) { ended = true; break; }
        const char *b = h.constData();
        const qint64 size = tarNumber(b + 124, 12);
        if (size < 0) break;
        const qint64 padded = (size + 511) & ~qint64(511);
        const char type = b[156];
        QString name = tarString(b, 100);
        if (memcmp(b + 257, "ustar", 5) == 0) {
            const QString prefix = tarString(b + 345, 155);
            if (!prefix.isEmpty()) name = prefix + u'/' + name;
        }
        if (type == 'L' || type == 'x') {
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
        if (type == 'g') { if (!in.skip(padded)) break; continue; }
        if (!longName.isEmpty()) { name = longName; longName.clear(); }
        name = clean(name);
        ++files;
        const bool regular = type == '0' || type == '\0' || type == '7';
        const QString file = name.section(u'/', -1);
        if (!name.endsWith(u'/') && !name.isEmpty()) {
            if (startsWithAny(name, {"usr/share/ppd/", "usr/share/cups/model/", "usr/share/cups/drv/", "usr/lib/cups/driver/", "opt/"})
                && (file.endsWith(QLatin1String(".ppd"), Qt::CaseInsensitive) || file.endsWith(QLatin1String(".ppd.gz"), Qt::CaseInsensitive)
                    || file.endsWith(QLatin1String(".drv")) || name.startsWith(QLatin1String("usr/lib/cups/driver/"))))
                d.ppds << u'/' + name;
            else if (name.startsWith(QLatin1String("usr/lib/cups/filter/"))) d.filters << u'/' + name;
            else if (name.startsWith(QLatin1String("usr/lib/cups/backend/"))) d.backends << u'/' + name;
            if ((name.contains(QLatin1String("/sane/libsane-")) || name.startsWith(QLatin1String("etc/sane.d/"))) && (regular || type == '2'))
                d.sane << u'/' + name;
            if (name.startsWith(QLatin1String("etc/init.d/")) && regular && !file.isEmpty()) d.services << file;
            if ((startsWithAny(name, {"lib/modules/", "usr/lib/modules/"}) && name.contains(QLatin1String(".ko")))
                || (name.startsWith(QLatin1String("usr/src/")) && file == QLatin1String("dkms.conf")))
                d.kernel << u'/' + name;
        }
        if (regular && size >= 20) {
            const QByteArray head = in.read(512);
            if (head.size() < 512) break;
            const QString chip = elfChip(head.constData(), head.size());
            if (!chip.isEmpty() && !d.elf.contains(chip)) d.elf << chip;
            if (!in.skip(padded - 512)) break;
            continue;
        }
        if (!in.skip(padded)) break;
    }
    p.kill();
    p.waitForFinished(2000);
    if (!ended && files == 0) {
        d.error = QStringLiteral("its files couldn't be read");
        return d;
    }
    d.ppds.removeDuplicates();
    d.services.removeDuplicates();
    d.ok = true;
    return d;
}

QString makerOf(const DebFacts &d)
{
    for (const QString &text : {d.package, d.maintainer, d.summary, d.homepage}) {
        if (const Maker *m = makerIn(text)) return QString::fromLatin1(m->name);
    }
    return {};
}
}
