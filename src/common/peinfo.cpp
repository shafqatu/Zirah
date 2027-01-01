#include "peinfo.h"

#include "packagekind.h"

#include <QBuffer>
#include <QCoreApplication>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QJsonArray>
#include <QList>
#include <QImageReader>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QSysInfo>

#include <openssl/asn1.h>
#include <openssl/bio.h>
#include <openssl/cms.h>
#include <openssl/evp.h>
#include <openssl/objects.h>
#include <openssl/pkcs7.h>
#include <openssl/ts.h>
#include <openssl/x509.h>
#include <openssl/x509v3.h>

#include <algorithm>
#include <cstring>
#include <ctime>
#include <functional>
#include <memory>

namespace peinfo
{
namespace
{
QString tr(const char *s) { return QCoreApplication::translate("peinfo", s); }

// Caps: a booby-trapped file mustn't make Zirah read or keep much
constexpr int kMaxResources = 4096;
constexpr qint64 kMaxIconBytes = 4 * 1024 * 1024;
constexpr qint64 kMaxVersionBytes = 256 * 1024;
constexpr qint64 kMaxManifestBytes = 64 * 1024;
constexpr qint64 kMaxCertBytes = 4 * 1024 * 1024;
constexpr qint64 kMaxMsiTableBytes = 16 * 1024 * 1024;
constexpr int kMaxIconSide = 1024;

// ---- reading the file ----------------------------------------------------------------
// Random access with a small cache: headers and resource trees are many small reads
class Reader
{
  public:
    explicit Reader(const QString &path) : m_file(path)
    {
        m_ok = m_file.open(QIODevice::ReadOnly);
        m_size = m_ok ? m_file.size() : 0;
    }
    /** A file already in memory (a program kept inside an MSI) */
    explicit Reader(const QByteArray &data) : m_memory(data), m_inMemory(true), m_ok(true), m_size(data.size()) {}
    bool ok() const { return m_ok; }
    qint64 size() const { return m_size; }

    QByteArray read(qint64 off, qint64 len)
    {
        if (!m_ok || off < 0 || len <= 0 || off >= m_size) return {};
        len = std::min(len, m_size - off);
        if (m_inMemory) return m_memory.mid(off, len);
        if (len <= 4096) {
            if (off < m_cacheAt || off + len > m_cacheAt + m_cache.size()) {
                m_cacheAt = off & ~qint64(4095);
                if (!m_file.seek(m_cacheAt)) return {};
                m_cache = m_file.read(65536);
            }
            return m_cache.mid(off - m_cacheAt, len);
        }
        if (!m_file.seek(off)) return {};
        return m_file.read(len);
    }
    quint16 u16(qint64 off)
    {
        const QByteArray b = read(off, 2);
        return b.size() == 2 ? quint16(quint8(b[0]) | (quint8(b[1]) << 8)) : 0;
    }
    quint32 u32(qint64 off)
    {
        const QByteArray b = read(off, 4);
        return b.size() == 4 ? quint32(quint8(b[0])) | (quint32(quint8(b[1])) << 8) | (quint32(quint8(b[2])) << 16) | (quint32(quint8(b[3])) << 24) : 0;
    }
    /** Hand [off, off + len) to @p take in big pieces; false when the file is shorter. */
    bool feed(qint64 off, qint64 len, const std::function<void(const char *, qint64)> &take)
    {
        if (len < 0 || off < 0 || off + len > m_size) return false;
        if (m_inMemory) {
            take(m_memory.constData() + off, len);
            return true;
        }
        if (!m_file.seek(off)) return false;
        QByteArray buf;
        while (len > 0) {
            buf = m_file.read(std::min<qint64>(len, 1 << 20));
            if (buf.isEmpty()) return false;
            take(buf.constData(), buf.size());
            len -= buf.size();
        }
        return true;
    }

  private:
    QFile m_file;
    QByteArray m_memory;
    bool m_inMemory = false;
    bool m_ok = false;
    qint64 m_size = 0;
    QByteArray m_cache;
    qint64 m_cacheAt = -1;
};

quint16 le16(const QByteArray &b, qsizetype at)
{
    return at >= 0 && at + 2 <= b.size() ? quint16(quint8(b[at]) | (quint8(b[at + 1]) << 8)) : 0;
}
quint32 le32(const QByteArray &b, qsizetype at)
{
    return at >= 0 && at + 4 <= b.size() ? quint32(le16(b, at)) | (quint32(le16(b, at + 2)) << 16) : 0;
}

QString cleanText(QString s)
{
    const qsizetype nul = s.indexOf(QChar(0));
    if (nul >= 0) s.truncate(nul);
    QString out;
    for (const QChar c : std::as_const(s))
        if (c.category() != QChar::Other_Control && !c.isNonCharacter()) out += c;
    return out.simplified().left(200);
}

QString utf16At(const QByteArray &b, qsizetype at, qsizetype maxChars)
{
    QString s;
    for (qsizetype i = 0; i < maxChars && at + 2 * i + 2 <= b.size(); ++i) {
        const quint16 c = le16(b, at + 2 * i);
        if (c == 0) break;
        s += QChar(c);
    }
    return s;
}

// ---- PE headers ----------------------------------------------------------------------
struct Section
{
    QByteArray name;
    quint32 va = 0, vsize = 0, rawPtr = 0, rawSize = 0;
};

struct Pe
{
    bool ok = false;
    quint32 lfanew = 0;
    quint16 machine = 0, characteristics = 0, magic = 0, subsystem = 0;
    bool plus = false;
    quint32 sizeOfHeaders = 0;
    quint32 dirVa[16] = {}, dirSize[16] = {};
    quint32 ndirs = 0;
    QList<Section> sections;
    qint64 checksumAt = 0, securityEntryAt = 0;   // file offsets, for Authenticode
    qint64 overlay = 0;                           // where the image ends (installers keep their data after it)

    qint64 offsetOf(quint32 rva) const
    {
        for (const Section &s : sections) {
            const quint32 span = std::max(s.vsize, s.rawSize);
            if (rva >= s.va && rva - s.va < span) {
                const quint32 in = rva - s.va;
                if (in >= s.rawSize) return -1;   // in memory only (zero-filled)
                return qint64(s.rawPtr) + in;
            }
        }
        if (rva < sizeOfHeaders) return rva;
        return -1;
    }
};

Pe readPe(Reader &r)
{
    Pe pe;
    pe.lfanew = r.u32(0x3c);
    if (pe.lfanew < 0x40 || pe.lfanew > r.size() - 24 || r.read(pe.lfanew, 4) != QByteArray("PE\0\0", 4)) return pe;
    const QByteArray coff = r.read(pe.lfanew + 4, 20);
    if (coff.size() < 20) return pe;
    pe.machine = le16(coff, 0);
    const quint16 nsections = le16(coff, 2);
    const quint16 optSize = le16(coff, 16);
    pe.characteristics = le16(coff, 18);
    const qint64 opt = pe.lfanew + 24;
    const QByteArray o = r.read(opt, std::min<quint16>(optSize, 240));
    pe.magic = le16(o, 0);
    if (pe.magic != 0x10b && pe.magic != 0x20b) return pe;
    pe.plus = pe.magic == 0x20b;
    if (o.size() < (pe.plus ? 112 : 96)) return pe;
    pe.sizeOfHeaders = le32(o, 60);
    pe.subsystem = le16(o, 68);
    pe.checksumAt = opt + 64;
    pe.ndirs = std::min<quint32>(16, le32(o, pe.plus ? 108 : 92));
    const qsizetype dirs = pe.plus ? 112 : 96;
    for (quint32 i = 0; i < pe.ndirs && dirs + 8 * i + 8 <= o.size(); ++i) {
        pe.dirVa[i] = le32(o, dirs + 8 * i);
        pe.dirSize[i] = le32(o, dirs + 8 * i + 4);
    }
    pe.securityEntryAt = opt + dirs + 8 * 4;
    const qint64 table = opt + optSize;
    const QByteArray st = r.read(table, qint64(std::min<quint16>(nsections, 96)) * 40);
    qint64 end = pe.sizeOfHeaders;
    for (qsizetype i = 0; i + 40 <= st.size(); i += 40) {
        Section s;
        s.name = st.mid(i, 8);
        const qsizetype nul = s.name.indexOf('\0');
        if (nul >= 0) s.name.truncate(nul);
        s.vsize = le32(st, i + 8);
        s.va = le32(st, i + 12);
        s.rawSize = le32(st, i + 16);
        s.rawPtr = le32(st, i + 20);
        if (s.rawSize && qint64(s.rawPtr) + s.rawSize <= r.size()) end = std::max(end, qint64(s.rawPtr) + s.rawSize);
        else if (s.rawSize && s.rawPtr < r.size()) end = std::max<qint64>(end, r.size());
        pe.sections << s;
    }
    pe.overlay = end;
    pe.ok = true;
    return pe;
}

// ---- resources -----------------------------------------------------------------------
struct Res
{
    quint32 type = 0;
    QString typeName;   // a named type ("DATA"), or ""
    quint32 id = 0;
    QString name;       // a named resource, or ""
    quint32 rva = 0, size = 0;
};

constexpr quint32 RT_ICON = 3, RT_RCDATA = 10, RT_GROUP_ICON = 14, RT_VERSION = 16, RT_MANIFEST = 24;

QList<Res> readResources(Reader &r, const Pe &pe)
{
    QList<Res> out;
    if (pe.ndirs <= 2 || !pe.dirVa[2] || !pe.dirSize[2]) return out;
    const qint64 base = pe.offsetOf(pe.dirVa[2]);
    if (base < 0) return out;
    const qint64 limit = std::min<qint64>(r.size() - base, std::max<quint32>(pe.dirSize[2], 1u << 20));
    auto nameAt = [&](quint32 off) {
        const quint16 n = r.u16(base + off);
        if (qint64(off) + 2 + 2 * qint64(n) > limit) return QString();
        return utf16At(r.read(base + off + 2, 2 * qint64(std::min<quint16>(n, 256))), 0, 256);
    };
    struct Entry { quint32 id; QString name; quint32 off; bool dir; };
    auto entries = [&](quint32 off) {
        QList<Entry> list;
        if (qint64(off) + 16 > limit) return list;
        const int n = r.u16(base + off + 12) + r.u16(base + off + 14);
        const QByteArray e = r.read(base + off + 16, 8 * qint64(std::min(n, kMaxResources)));
        for (qsizetype i = 0; i + 8 <= e.size(); i += 8) {
            const quint32 name = le32(e, i), to = le32(e, i + 4);
            Entry x;
            x.id = (name & 0x80000000u) ? 0 : name;
            if (name & 0x80000000u) x.name = nameAt(name & 0x7fffffffu);
            x.off = to & 0x7fffffffu;
            x.dir = to & 0x80000000u;
            list << x;
        }
        return list;
    };
    for (const Entry &type : entries(0)) {
        if (!type.dir || type.off == 0) continue;
        for (const Entry &item : entries(type.off)) {
            if (!item.dir || item.off == 0 || item.off == type.off) continue;
            const QList<Entry> langs = entries(item.off);
            for (const Entry &lang : langs) {
                if (lang.dir || qint64(lang.off) + 16 > limit) continue;
                Res res;
                res.type = type.id;
                res.typeName = type.name;
                res.id = item.id;
                res.name = item.name;
                res.rva = r.u32(base + lang.off);
                res.size = r.u32(base + lang.off + 4);
                out << res;
                if (out.size() >= kMaxResources) return out;
                break;   // the first language is enough
            }
        }
    }
    return out;
}

QByteArray resourceData(Reader &r, const Pe &pe, const Res &res, qint64 cap)
{
    if (res.size == 0 || res.size > cap) return {};
    const qint64 off = pe.offsetOf(res.rva);
    if (off < 0) return {};
    const QByteArray d = r.read(off, res.size);
    return d.size() == qsizetype(res.size) ? d : QByteArray();
}

// The first bytes of a resource, without reading all of it
QByteArray resourceHead(Reader &r, const Pe &pe, const Res &res, qint64 n)
{
    const qint64 off = pe.offsetOf(res.rva);
    return off < 0 || res.size == 0 ? QByteArray() : r.read(off, std::min<qint64>(n, res.size));
}

// ---- the version resource ------------------------------------------------------------
struct VNode
{
    qsizetype at = 0, end = 0, value = 0, children = 0;
    quint16 valueLength = 0, type = 0;
    QString key;
};

bool vnode(const QByteArray &d, qsizetype at, qsizetype parentEnd, VNode &n)
{
    if (at + 6 > parentEnd) return false;
    const quint16 len = le16(d, at);
    if (len < 6) return false;
    n.at = at;
    n.end = std::min<qsizetype>(at + len, parentEnd);
    n.valueLength = le16(d, at + 2);
    n.type = le16(d, at + 4);
    n.key = utf16At(d.left(n.end), at + 6, 64);
    qsizetype p = at + 6 + 2 * (n.key.size() + 1);
    p = (p + 3) & ~qsizetype(3);
    n.value = p;
    const qsizetype bytes = n.type == 1 ? 2 * qsizetype(n.valueLength) : n.valueLength;
    n.children = (p + bytes + 3) & ~qsizetype(3);
    return true;
}

QList<VNode> vchildren(const QByteArray &d, const VNode &parent)
{
    QList<VNode> out;
    qsizetype p = parent.children;
    while (p + 6 <= parent.end && out.size() < 512) {
        VNode c;
        if (!vnode(d, p, parent.end, c)) break;
        out << c;
        p = (c.end + 3) & ~qsizetype(3);
    }
    return out;
}

QString tidyVersion(QString v)
{
    v = cleanText(v);
    v.replace(QStringLiteral(", "), QStringLiteral("."));
    v.replace(u',', u'.');
    // "6.11.1+5469bd0d…" -> "6.11.1" (build marks); "Release 0.81" -> "0.81" (words before it)
    static const QRegularExpression meta(QStringLiteral("^(v?\\d+(\\.\\d+)*)\\+\\S*"));
    if (const auto m = meta.match(v); m.hasMatch()) v = m.captured(1) + v.mid(m.capturedLength());
    static const QRegularExpression wordsFirst(QStringLiteral("^[A-Za-z][A-Za-z ]{0,20}?\\s+v?(\\d+(\\.\\d+)+)\\b"));
    if (const auto m = wordsFirst.match(v); m.hasMatch()) v = m.captured(1);
    // "8.7.1.0" -> "8.7.1"
    static const QRegularExpression fourth(QStringLiteral("^(\\d+\\.\\d+\\.\\d+)\\.0$"));
    if (const auto m = fourth.match(v); m.hasMatch()) v = m.captured(1);
    return v.trimmed().left(40);
}

// Who made it, without the e-mail address or website some put there ("Don HO don.h@free.fr")
QString tidyCompany(QString c)
{
    static const QRegularExpression noise(QStringLiteral("<?[\\w.+-]+@[\\w-]+(\\.[\\w-]+)+>?|\\(?https?://\\S+\\)?|\\(?www\\.\\S+\\)?"));
    c.replace(noise, QString());
    c = c.simplified();
    while (c.endsWith(u',') || c.endsWith(u'-') || c.endsWith(u'(')) c = c.chopped(1).trimmed();
    return c;
}

VersionInfo parseVersion(const QByteArray &d, QHash<QString, QString> *all = nullptr)
{
    VersionInfo vi;
    VNode root;
    if (!vnode(d, 0, d.size(), root) || root.key != QLatin1String("VS_VERSION_INFO")) return vi;
    QString fixedProduct;
    if (root.valueLength >= 52 && le32(d, root.value) == 0xfeef04bd) {
        const quint32 ms = le32(d, root.value + 16), ls = le32(d, root.value + 20);
        fixedProduct = tidyVersion(QStringLiteral("%1.%2.%3.%4").arg(ms >> 16).arg(ms & 0xffff).arg(ls >> 16).arg(ls & 0xffff));
    }
    // The string tables: US English first, then the others for what's missing
    QList<QHash<QString, QString>> tables;
    QList<QString> tableKeys;
    for (const VNode &c : vchildren(d, root)) {
        if (c.key != QLatin1String("StringFileInfo")) continue;
        for (const VNode &t : vchildren(d, c)) {
            QHash<QString, QString> table;
            for (const VNode &s : vchildren(d, t)) {
                if (s.value >= s.end) continue;
                table.insert(s.key, cleanText(utf16At(d.left(s.end), s.value, 1024)));
            }
            tables << table;
            tableKeys << t.key.toLower();
        }
    }
    QHash<QString, QString> strings;
    for (const QString &prefer : {QStringLiteral("0409"), QStringLiteral("0000"), QString()}) {
        for (qsizetype i = 0; i < tables.size(); ++i) {
            if (!prefer.isEmpty() && !tableKeys.at(i).startsWith(prefer)) continue;
            for (auto it = tables.at(i).begin(); it != tables.at(i).end(); ++it)
                if (!strings.contains(it.key()) || strings.value(it.key()).isEmpty()) strings.insert(it.key(), it.value());
        }
    }
    vi.product = strings.value(QStringLiteral("ProductName"));
    vi.company = strings.value(QStringLiteral("CompanyName"));
    vi.description = strings.value(QStringLiteral("FileDescription"));
    vi.productVersion = tidyVersion(strings.value(QStringLiteral("ProductVersion")));
    vi.fileVersion = tidyVersion(strings.value(QStringLiteral("FileVersion")));
    vi.originalFilename = strings.value(QStringLiteral("OriginalFilename"));
    vi.internalName = strings.value(QStringLiteral("InternalName"));
    vi.comments = strings.value(QStringLiteral("Comments"));
    if (vi.productVersion.isEmpty()) vi.productVersion = vi.fileVersion.isEmpty() ? fixedProduct : vi.fileVersion;
    // "8.71" beside a file version "8.7.1": the same number, written more plainly
    if (QString(vi.productVersion).remove(u'.') == QString(vi.fileVersion).remove(u'.') && vi.fileVersion.count(u'.') > vi.productVersion.count(u'.'))
        vi.productVersion = vi.fileVersion;
    if (all) *all = strings;
    return vi;
}

// ---- icons ---------------------------------------------------------------------------
// One icon image: PNG, or a DIB (BITMAPINFOHEADER, the colours, then the AND mask), as in .ico files
QImage decodeIconImage(const QByteArray &data)
{
    if (data.startsWith("\x89PNG")) {
        QBuffer buf;
        buf.setData(data);
        QImageReader reader(&buf, "png");
        const QSize side = reader.size();
        if (!side.isValid() || side.width() > kMaxIconSide || side.height() > kMaxIconSide) return {};
        return reader.read().convertToFormat(QImage::Format_ARGB32);
    }
    if (data.size() < 40) return {};
    const quint32 headerSize = le32(data, 0);
    if (headerSize < 40 || headerSize > quint32(data.size())) return {};
    const qint32 w = qint32(le32(data, 4)), h2 = qint32(le32(data, 8));
    const quint16 bpp = le16(data, 14);
    const quint32 compression = le32(data, 16), used = le32(data, 32);
    if (w <= 0 || w > kMaxIconSide || h2 == 0) return {};
    const int h = std::abs(h2) / 2;
    if (h <= 0 || h > kMaxIconSide) return {};
    if (compression != 0 && !(compression == 3 && bpp == 32)) return {};
    if (bpp != 1 && bpp != 4 && bpp != 8 && bpp != 24 && bpp != 32) return {};
    const int colours = bpp <= 8 ? int(used ? std::min<quint32>(used, 256) : (1u << bpp)) : 0;
    const qint64 palette = headerSize + (compression == 3 && headerSize == 40 ? 12 : 0);
    const qint64 pixels = palette + 4 * colours;
    const qint64 stride = ((qint64(w) * bpp + 31) / 32) * 4, maskStride = ((qint64(w) + 31) / 32) * 4;
    if (pixels + stride * h > data.size()) return {};
    const qint64 mask = pixels + stride * h;
    const bool hasMask = mask + maskStride * h <= data.size();
    const bool bottomUp = h2 > 0;
    const uchar *p = reinterpret_cast<const uchar *>(data.constData());
    QImage img(w, h, QImage::Format_ARGB32);
    if (img.isNull()) return {};
    bool anyAlpha = false;
    for (int y = 0; y < h; ++y) {
        const int src = bottomUp ? h - 1 - y : y;
        const uchar *row = p + pixels + stride * src;
        QRgb *out = reinterpret_cast<QRgb *>(img.scanLine(y));
        for (int x = 0; x < w; ++x) {
            if (bpp == 32) {
                const uchar *px = row + 4 * x;
                if (px[3]) anyAlpha = true;
                out[x] = qRgba(px[2], px[1], px[0], px[3]);
            } else if (bpp == 24) {
                const uchar *px = row + 3 * x;
                out[x] = qRgb(px[2], px[1], px[0]);
            } else {
                int index;
                if (bpp == 8) index = row[x];
                else if (bpp == 4) index = (row[x / 2] >> ((x % 2) ? 0 : 4)) & 0x0f;
                else index = (row[x / 8] >> (7 - x % 8)) & 1;
                if (index >= colours) index = 0;
                const uchar *c = p + palette + 4 * index;
                out[x] = colours ? qRgb(c[2], c[1], c[0]) : qRgb(0, 0, 0);
            }
        }
    }
    if (bpp == 32 && anyAlpha) return img;
    for (int y = 0; y < h; ++y) {
        const int src = bottomUp ? h - 1 - y : y;
        QRgb *out = reinterpret_cast<QRgb *>(img.scanLine(y));
        const uchar *row = hasMask ? p + mask + maskStride * src : nullptr;
        for (int x = 0; x < w; ++x) {
            const bool clear = row && ((row[x / 8] >> (7 - x % 8)) & 1);
            out[x] = clear ? qRgba(0, 0, 0, 0) : (out[x] | 0xff000000u);
        }
    }
    return img;
}

struct IconChoice
{
    int side = 0;        // 256 for "0" (256 or more)
    int bits = 0;
    quint32 bytes = 0;
    quint32 idOrOffset = 0;
};

// Best first: the smallest at least @p want, else the largest; more colours first
QList<IconChoice> rankIcons(QList<IconChoice> list, int want)
{
    std::stable_sort(list.begin(), list.end(), [want](const IconChoice &a, const IconChoice &b) {
        const bool aBig = a.side >= want, bBig = b.side >= want;
        if (aBig != bBig) return aBig;
        if (a.side != b.side) return aBig ? a.side < b.side : a.side > b.side;
        if (a.bits != b.bits) return a.bits > b.bits;
        return a.bytes > b.bytes;
    });
    return list;
}

QImage fitted(QImage img, int size)
{
    if (img.isNull() || size <= 0) return img;
    if (img.width() == size && img.height() == size) return img;
    img = img.scaled(size, size, Qt::KeepAspectRatio, Qt::SmoothTransformation).convertToFormat(QImage::Format_ARGB32);
    if (img.width() == img.height()) return img;
    QImage square(std::max(img.width(), img.height()), std::max(img.width(), img.height()), QImage::Format_ARGB32);
    square.fill(Qt::transparent);
    for (int y = 0; y < img.height(); ++y)
        std::memcpy(square.scanLine(y + (square.height() - img.height()) / 2) + 4 * ((square.width() - img.width()) / 2), img.constScanLine(y), 4 * img.width());
    return square;
}

// An .ico file's best image
QImage iconFromIco(const QByteArray &ico, int want)
{
    if (ico.size() < 6 || le16(ico, 0) != 0 || le16(ico, 2) != 1) return {};
    const int n = std::min<int>(le16(ico, 4), 64);
    QList<IconChoice> list;
    for (int i = 0; i < n && 6 + 16 * i + 16 <= ico.size(); ++i) {
        const qsizetype e = 6 + 16 * i;
        IconChoice c;
        c.side = quint8(ico[e]) ? quint8(ico[e]) : 256;
        c.bits = le16(ico, e + 6);
        c.bytes = le32(ico, e + 8);
        c.idOrOffset = le32(ico, e + 12);
        list << c;
    }
    for (const IconChoice &c : rankIcons(list, want)) {
        if (c.bytes == 0 || c.bytes > kMaxIconBytes || qint64(c.idOrOffset) + c.bytes > ico.size()) continue;
        QImage img = decodeIconImage(ico.mid(c.idOrOffset, c.bytes));
        if (!img.isNull()) return img;
    }
    return {};
}

// A program's icon group: index >= 0 counts groups, < 0 is a resource id
QImage iconFromPe(Reader &r, const Pe &pe, const QList<Res> &res, int index, int want)
{
    QList<const Res *> groups;
    for (const Res &x : res)
        if (x.type == RT_GROUP_ICON && x.typeName.isEmpty()) groups << &x;
    const Res *group = nullptr;
    if (index >= 0) {
        if (index < groups.size()) group = groups.at(index);
    } else {
        for (const Res *g : std::as_const(groups))
            if (g->name.isEmpty() && g->id == quint32(-index)) group = g;
    }
    if (!group) return {};
    const QByteArray dir = resourceData(r, pe, *group, 64 * 1024);
    if (dir.size() < 6 || le16(dir, 2) != 1) return {};
    QList<IconChoice> list;
    const int n = std::min<int>(le16(dir, 4), 64);
    for (int i = 0; i < n && 6 + 14 * i + 14 <= dir.size(); ++i) {
        const qsizetype e = 6 + 14 * i;
        IconChoice c;
        c.side = quint8(dir[e]) ? quint8(dir[e]) : 256;
        c.bits = le16(dir, e + 6);
        c.bytes = le32(dir, e + 8);
        c.idOrOffset = le16(dir, e + 12);
        list << c;
    }
    for (const IconChoice &c : rankIcons(list, want)) {
        for (const Res &x : res) {
            if (x.type != RT_ICON || !x.typeName.isEmpty() || !x.name.isEmpty() || x.id != c.idOrOffset) continue;
            QImage img = decodeIconImage(resourceData(r, pe, x, kMaxIconBytes));
            if (!img.isNull()) return img;
            break;
        }
    }
    return {};
}

// ---- OLE compound files (MSI) ---------------------------------------------------------
class Cfb
{
  public:
    struct Entry
    {
        QString name;          // as stored (MSI names are encoded: see msiName())
        QByteArray rawName;    // UTF-16LE with its terminator, for the signature's order
        int type = 0;          // 1 storage, 2 stream, 5 root
        quint32 left = 0xffffffff, right = 0xffffffff, child = 0xffffffff;
        QByteArray clsid;
        quint32 start = 0;
        quint64 size = 0;
    };

    explicit Cfb(Reader &r) : m_r(r) {}

    bool open()
    {
        const QByteArray h = m_r.read(0, 512);
        if (h.size() < 512 || !h.startsWith("\xd0\xcf\x11\xe0\xa1\xb1\x1a\xe1")) return false;
        const quint16 shift = le16(h, 0x1e), miniShift = le16(h, 0x20);
        if ((shift != 9 && shift != 12) || miniShift != 6) return false;
        m_sector = 1 << shift;
        m_v4 = le16(h, 0x1a) == 4;
        m_miniCutoff = le32(h, 0x38);
        const quint32 fatSectors = le32(h, 0x2c);
        const quint32 firstDir = le32(h, 0x30), firstMiniFat = le32(h, 0x3c), firstDifat = le32(h, 0x44);
        const qint64 maxSectors = m_r.size() / m_sector + 1;
        if (fatSectors > maxSectors) return false;
        // The FAT's sectors: 109 in the header, the rest in the DIFAT chain
        QList<quint32> fatList;
        for (int i = 0; i < 109 && quint32(fatList.size()) < fatSectors; ++i) fatList << le32(h, 0x4c + 4 * i);
        quint32 difat = firstDifat;
        for (int guard = 0; quint32(fatList.size()) < fatSectors && difat < 0xfffffffa && guard < maxSectors; ++guard) {
            const QByteArray d = sector(difat);
            if (d.isEmpty()) return false;
            for (int i = 0; i < m_sector / 4 - 1 && quint32(fatList.size()) < fatSectors; ++i) fatList << le32(d, 4 * i);
            difat = le32(d, m_sector - 4);
        }
        for (const quint32 s : std::as_const(fatList)) {
            const QByteArray d = sector(s);
            if (d.isEmpty()) return false;
            for (int i = 0; i < m_sector / 4; ++i) m_fat << le32(d, 4 * i);
        }
        // The directory
        const QByteArray dir = chain(firstDir, 64ll * 1024 * 1024);
        for (qsizetype at = 0; at + 128 <= dir.size() && m_entries.size() < 65536; at += 128) {
            Entry e;
            const quint16 nameLen = std::min<quint16>(le16(dir, at + 64), 64);
            e.rawName = dir.mid(at, nameLen);
            e.name = utf16At(dir.mid(at, 64), 0, 32);
            e.type = quint8(dir[at + 66]);
            e.left = le32(dir, at + 68);
            e.right = le32(dir, at + 72);
            e.child = le32(dir, at + 76);
            e.clsid = dir.mid(at + 80, 16);
            e.start = le32(dir, at + 116);
            e.size = le32(dir, at + 120) | (m_v4 ? quint64(le32(dir, at + 124)) << 32 : 0);
            m_entries << e;
        }
        if (m_entries.isEmpty() || m_entries.first().type != 5) return false;
        m_miniFat.clear();
        const QByteArray mf = chain(firstMiniFat, 64ll * 1024 * 1024);
        for (qsizetype i = 0; i + 4 <= mf.size(); i += 4) m_miniFat << le32(mf, i);
        // The mini stream's sectors, in order
        quint32 s = m_entries.first().start;
        for (qint64 guard = 0; s < 0xfffffffa && s < quint32(m_fat.size()) && guard < maxSectors; ++guard) {
            m_miniSectors << s;
            s = m_fat.at(s);
        }
        return true;
    }

    const QList<Entry> &entries() const { return m_entries; }
    const Entry &root() const { return m_entries.first(); }

    /** The children of a storage (the root is 0), by walking its tree. */
    QList<int> children(int storage) const
    {
        QList<int> out, todo{int(m_entries.value(storage).child)};
        QSet<int> seen;
        while (!todo.isEmpty()) {
            const quint32 i = quint32(todo.takeLast());
            if (i >= quint32(m_entries.size()) || seen.contains(int(i))) continue;
            seen.insert(int(i));
            out << int(i);
            todo << int(m_entries.at(i).left) << int(m_entries.at(i).right);
        }
        return out;
    }

    int find(const QString &name) const
    {
        for (int i = 1; i < m_entries.size(); ++i)
            if (m_entries.at(i).type == 2 && m_entries.at(i).name == name) return i;
        return -1;
    }

    QByteArray stream(int index, qint64 cap)
    {
        QByteArray out;
        if (index < 0 || index >= m_entries.size() || qint64(m_entries.at(index).size) > cap) return out;
        feed(index, [&](const char *p, qint64 n) { out.append(p, n); });
        return out;
    }

    /** The stream's bytes, in pieces; false when its chain is broken. */
    bool feed(int index, const std::function<void(const char *, qint64)> &take)
    {
        const Entry &e = m_entries.at(index);
        qint64 left = qint64(e.size);
        if (left == 0) return true;
        const qint64 maxSectors = m_r.size() / m_sector + 1;
        if (e.size < m_miniCutoff) {
            quint32 s = e.start;
            for (qint64 guard = 0; left > 0; ++guard) {
                if (s >= quint32(m_miniFat.size()) || guard > maxSectors * (m_sector / 64)) return false;
                const qint64 at = qint64(s) * 64;
                const qint64 big = at / m_sector;
                if (big >= m_miniSectors.size()) return false;
                const QByteArray d = m_r.read((qint64(m_miniSectors.at(big)) + 1) * m_sector + at % m_sector, std::min<qint64>(64, left));
                if (d.isEmpty()) return false;
                take(d.constData(), d.size());
                left -= d.size();
                s = m_miniFat.at(s);
            }
            return true;
        }
        quint32 s = e.start;
        for (qint64 guard = 0; left > 0;) {
            if (s >= quint32(m_fat.size()) || guard > maxSectors) return false;
            // Runs of following sectors are read at once
            quint32 run = 1;
            while (run < 256 && qint64(run) * m_sector < left && s + run < quint32(m_fat.size()) && m_fat.at(s + run - 1) == s + run) ++run;
            const qint64 want = std::min<qint64>(qint64(run) * m_sector, left);
            const QByteArray d = m_r.read((qint64(s) + 1) * m_sector, want);
            if (d.size() != want) return false;
            take(d.constData(), d.size());
            left -= d.size();
            s = m_fat.at(s + run - 1);
            guard += run;
        }
        return true;
    }

  private:
    QByteArray sector(quint32 s)
    {
        if (s >= 0xfffffffa) return {};
        const QByteArray d = m_r.read((qint64(s) + 1) * m_sector, m_sector);
        return d.size() == m_sector ? d : QByteArray();
    }
    QByteArray chain(quint32 s, qint64 cap)
    {
        QByteArray out;
        const qint64 maxSectors = m_r.size() / m_sector + 1;
        for (qint64 guard = 0; s < 0xfffffffa && s < quint32(m_fat.size()) && guard < maxSectors && out.size() < cap; ++guard) {
            const QByteArray d = sector(s);
            if (d.isEmpty()) break;
            out += d;
            s = m_fat.at(s);
        }
        return out;
    }

    Reader &m_r;
    int m_sector = 512;
    bool m_v4 = false;
    quint32 m_miniCutoff = 4096;
    QList<quint32> m_fat, m_miniFat, m_miniSectors;
    QList<Entry> m_entries;
};

// MSI stream names pack two characters of [0-9A-Za-z._] into one; tables start with U+4840
QString msiName(const QString &in)
{
    auto letter = [](int x) -> QChar {
        if (x < 10) return QChar('0' + x);
        if (x < 36) return QChar('A' + x - 10);
        if (x < 62) return QChar('a' + x - 36);
        return x == 62 ? QChar('.') : QChar('_');
    };
    QString out;
    for (const QChar ch : in) {
        const ushort c = ch.unicode();
        if (c >= 0x3800 && c < 0x4840) {
            if (c >= 0x4800) {
                out += letter(c - 0x4800);
            } else {
                const int v = c - 0x3800;
                out += letter(v & 0x3f);
                out += letter((v >> 6) & 0x3f);
            }
        } else {
            out += ch;
        }
    }
    return out;
}

QString decodeCodepage(const QByteArray &bytes, int codepage)
{
    if (codepage == 65001) return QString::fromUtf8(bytes);
    if (codepage > 0 && codepage != 1252) {
        QStringDecoder d(QStringLiteral("windows-%1").arg(codepage).toLatin1().constData());
        if (d.isValid()) return d.decode(bytes);
    }
    QStringDecoder w(QStringConverter::Latin1);
    QStringDecoder cp("windows-1252");
    return cp.isValid() ? QString(cp.decode(bytes)) : QString(w.decode(bytes));
}

// SummaryInformation (MS-OLEPS): property id -> text or number
QHash<int, QVariant> summaryProperties(const QByteArray &s)
{
    QHash<int, QVariant> out;
    if (s.size() < 48 || le16(s, 0) != 0xfffe) return out;
    const quint32 set = le32(s, 44);
    if (set + 8 > quint32(s.size())) return out;
    const quint32 count = std::min<quint32>(le32(s, set + 4), 64);
    int codepage = 1252;
    QList<QPair<int, quint32>> props;
    for (quint32 i = 0; i < count && set + 8 + 8 * i + 8 <= quint32(s.size()); ++i)
        props << qMakePair(int(le32(s, set + 8 + 8 * i)), le32(s, set + 12 + 8 * i));
    for (const auto &[id, off] : std::as_const(props))
        if (id == 1 && set + off + 6 <= quint32(s.size()) && le16(s, set + off) == 2) codepage = le16(s, set + off + 4);
    for (const auto &[id, off] : std::as_const(props)) {
        const qsizetype at = qsizetype(set) + off;
        if (at + 8 > s.size()) continue;
        const quint16 type = le16(s, at);
        if (type == 0x1e) {   // VT_LPSTR
            const quint32 n = le32(s, at + 4);
            if (n > 0 && at + 8 + n <= quint32(s.size()) && n < 64 * 1024) out.insert(id, cleanText(decodeCodepage(s.mid(at + 8, n), codepage)));
        } else if (type == 2) {
            out.insert(id, int(qint16(le16(s, at + 4))));
        } else if (type == 3) {
            out.insert(id, int(le32(s, at + 4)));
        }
    }
    return out;
}

struct Msi
{
    QHash<QString, QString> properties;   // the Property table
    QHash<int, QVariant> summary;
    bool ok = false;
};

Msi readMsi(Cfb &cfb)
{
    Msi msi;
    const int si = cfb.find(QStringLiteral("\005SummaryInformation"));
    if (si >= 0) msi.summary = summaryProperties(cfb.stream(si, 1 << 20));
    // The Property table, through the string pool
    QHash<QString, int> byName;
    for (int i = 1; i < cfb.entries().size(); ++i)
        if (cfb.entries().at(i).type == 2) byName.insert(msiName(cfb.entries().at(i).name), i);
    const QString table = QString(QChar(0x4840));
    const QByteArray pool = cfb.stream(byName.value(table + QStringLiteral("_StringPool"), -1), kMaxMsiTableBytes);
    const QByteArray data = cfb.stream(byName.value(table + QStringLiteral("_StringData"), -1), kMaxMsiTableBytes);
    const QByteArray props = cfb.stream(byName.value(table + QStringLiteral("Property"), -1), kMaxMsiTableBytes);
    msi.ok = si >= 0 || !props.isEmpty();
    if (pool.size() < 4 || props.isEmpty()) return msi;
    const int codepage = int(le16(pool, 0) | ((le16(pool, 2) & 0x7fff) << 16));
    const int refSize = (le16(pool, 2) & 0x8000) ? 3 : 2;
    QList<QPair<qint64, qint64>> strings{{0, 0}};   // id 0: none
    qint64 at = 0;
    for (qsizetype i = 4; i + 4 <= pool.size() && strings.size() < 1000000;) {
        const quint16 len = le16(pool, i), refs = le16(pool, i + 2);
        qint64 n;
        if (len == 0 && refs == 0) {
            strings << qMakePair(at, qint64(0));
            i += 4;
            continue;
        }
        if (len == 0) {   // over 64 KB: the length in the next entry
            if (i + 8 > pool.size()) break;
            n = (qint64(le16(pool, i + 6)) << 16) + le16(pool, i + 4);
            i += 8;
        } else {
            n = len;
            i += 4;
        }
        strings << qMakePair(at, n);
        at += n;
    }
    auto text = [&](quint32 id) {
        if (id == 0 || id >= quint32(strings.size())) return QString();
        const auto [off, n] = strings.at(id);
        if (off + n > data.size()) return QString();
        return decodeCodepage(data.mid(off, n), codepage);
    };
    auto ref = [&](qsizetype at) -> quint32 {
        if (at + refSize > props.size()) return 0;
        return refSize == 3 ? quint32(le16(props, at)) | (quint32(quint8(props[at + 2])) << 16) : le16(props, at);
    };
    const qsizetype rows = props.size() / (2 * refSize);
    for (qsizetype row = 0; row < rows; ++row) {
        const QString key = text(ref(row * refSize));
        if (!key.isEmpty()) msi.properties.insert(key, text(ref((rows + row) * refSize)));
    }
    return msi;
}

QImage msiIcon(Cfb &cfb, const Msi &msi, int want)
{
    // ARPPRODUCTICON names the Icon table's row; otherwise the first icon there
    const QString named = QStringLiteral("Icon.") + msi.properties.value(QStringLiteral("ARPPRODUCTICON"));
    QList<int> icons;
    for (int i = 1; i < cfb.entries().size(); ++i) {
        if (cfb.entries().at(i).type != 2) continue;
        const QString n = msiName(cfb.entries().at(i).name);
        if (n == named) icons.prepend(i);
        else if (n.startsWith(QLatin1String("Icon."))) icons << i;
    }
    for (const int i : std::as_const(icons).mid(0, 4)) {
        const QByteArray bytes = cfb.stream(i, 16 * 1024 * 1024);
        QImage img;
        if (bytes.startsWith("MZ")) {   // an icon kept as a program (the app's own .exe)
            Reader inner(bytes);
            const Pe pe = readPe(inner);
            if (pe.ok) img = iconFromPe(inner, pe, readResources(inner, pe), 0, want);
        } else {
            img = iconFromIco(bytes, want);
        }
        if (!img.isNull()) return img;
    }
    return {};
}

// ---- Windows shortcuts ---------------------------------------------------------------
Shortcut parseShortcut(const QByteArray &d)
{
    Shortcut s;
    if (d.size() < 0x4c || le32(d, 0) != 0x4c) return s;
    const quint32 flags = le32(d, 20);
    s.iconIndex = int(le32(d, 56));
    qsizetype at = 0x4c;
    if (flags & 0x1) at += 2 + le16(d, at);   // the target's ID list
    QString target;
    if (flags & 0x2) {   // LinkInfo
        const quint32 size = le32(d, at), headerSize = le32(d, at + 4), infoFlags = le32(d, at + 8);
        if (size < 0x1c || at + size > d.size()) return s;
        const QByteArray info = d.mid(at, size);
        auto ansi = [&](quint32 off) { return off && off < size ? decodeCodepage(info.mid(off, info.indexOf('\0', off) - off), 1252) : QString(); };
        auto wide = [&](quint32 off) { return off && off < size ? utf16At(info, off, 1024) : QString(); };
        QString base, suffix;
        if (infoFlags & 0x1) {
            base = headerSize >= 0x24 ? wide(le32(info, 0x1c)) : QString();
            if (base.isEmpty()) base = ansi(le32(info, 16));
        }
        if (infoFlags & 0x2) {
            const quint32 net = le32(info, 20);
            if (net && net + 20 < size) base = ansi(net + le32(info, net + 8));
        }
        suffix = headerSize >= 0x24 ? wide(le32(info, 0x20)) : QString();
        if (suffix.isEmpty()) suffix = ansi(le32(info, 24));
        if (!base.isEmpty() && !suffix.isEmpty() && !base.endsWith(u'\\')) base += u'\\';
        target = base + suffix;
        at += size;
    }
    const bool unicode = flags & 0x80;
    auto stringData = [&]() {
        const quint16 n = le16(d, at);
        at += 2;
        QString v;
        if (unicode) {
            v = utf16At(d.mid(at, 2 * qsizetype(n)) + QByteArray(2, '\0'), 0, n);
            at += 2 * qsizetype(n);
        } else {
            v = decodeCodepage(d.mid(at, n), 1252);
            at += n;
        }
        return cleanText(v);
    };
    if (flags & 0x04) s.description = stringData();
    if (flags & 0x08) s.relativePath = stringData();
    if (flags & 0x10) s.workingDir = stringData();
    if (flags & 0x20) s.arguments = stringData();
    if (flags & 0x40) s.iconLocation = stringData();
    // Extra data: the target with environment variables (%ProgramFiles%\…) when there's no LinkInfo
    for (int guard = 0; at + 8 <= d.size() && guard < 32; ++guard) {
        const quint32 size = le32(d, at), sig = le32(d, at + 4);
        if (size < 8 || at + size > d.size()) break;
        if (sig == 0xa0000001 && size >= 0x314 && target.isEmpty()) {
            target = utf16At(d, at + 8 + 260, 260);
            if (target.isEmpty()) target = decodeCodepage(d.mid(at + 8, d.indexOf('\0', at + 8) - at - 8), 1252);
        }
        at += size;
    }
    if (target.isEmpty() && !s.relativePath.isEmpty()) target = s.relativePath;
    s.target = cleanText(target);
    s.ok = true;
    return s;
}

// ---- Authenticode --------------------------------------------------------------------
template <typename T, void (*F)(T *)>
struct Free
{
    void operator()(T *p) const { if (p) F(p); }
};
using Pkcs7 = std::unique_ptr<PKCS7, Free<PKCS7, PKCS7_free>>;
using Store = std::unique_ptr<X509_STORE, Free<X509_STORE, X509_STORE_free>>;
using StoreCtx = std::unique_ptr<X509_STORE_CTX, Free<X509_STORE_CTX, X509_STORE_CTX_free>>;
using Bio = std::unique_ptr<BIO, Free<BIO, BIO_free_all>>;
using MdCtx = std::unique_ptr<EVP_MD_CTX, Free<EVP_MD_CTX, EVP_MD_CTX_free>>;

// One DER item: its content and where the next one starts
bool derItem(const uchar *&p, const uchar *end, int &tag, const uchar *&content, long &len)
{
    if (p >= end) return false;
    const uchar *q = p;
    int cls = 0;
    const int r = ASN1_get_object(&q, &len, &tag, &cls, long(end - p));
    if ((r & 0x80) || r == 0x21 || len < 0 || q + len > end) return false;
    content = q;
    p = q + len;
    return true;
}

// SpcIndirectDataContent: the digest's algorithm and value, and the bytes the signature covers
struct Indirect
{
    const EVP_MD *md = nullptr;
    QByteArray digest;
    const uchar *signedBytes = nullptr;
    long signedLength = 0;
};

bool readIndirect(PKCS7 *p7, Indirect &out)
{
    if (!PKCS7_type_is_signed(p7) || !p7->d.sign || !p7->d.sign->contents) return false;
    PKCS7 *contents = p7->d.sign->contents;
    char oid[64] = {};
    OBJ_obj2txt(oid, sizeof oid, contents->type, 1);
    if (qstrcmp(oid, "1.3.6.1.4.1.311.2.1.4") != 0) return false;
    ASN1_TYPE *other = contents->d.other;
    if (!other || other->type != V_ASN1_SEQUENCE || !other->value.sequence) return false;
    const uchar *p = other->value.sequence->data, *end = p + other->value.sequence->length;
    int tag;
    const uchar *seq;
    long seqLen;
    if (!derItem(p, end, tag, seq, seqLen) || tag != V_ASN1_SEQUENCE) return false;
    out.signedBytes = seq;
    out.signedLength = seqLen;
    const uchar *q = seq, *qEnd = seq + seqLen, *c;
    long n;
    if (!derItem(q, qEnd, tag, c, n)) return false;   // SpcAttributeTypeAndOptionalValue
    const uchar *digestInfo;
    long diLen;
    if (!derItem(q, qEnd, tag, digestInfo, diLen) || tag != V_ASN1_SEQUENCE) return false;
    const uchar *d = digestInfo, *dEnd = digestInfo + diLen, *alg;
    long algLen;
    if (!derItem(d, dEnd, tag, alg, algLen) || tag != V_ASN1_SEQUENCE) return false;
    const uchar *oidAt = alg;
    const uchar *oidContent;
    long oidLen;
    const uchar *a = alg;
    if (!derItem(a, alg + algLen, tag, oidContent, oidLen) || tag != V_ASN1_OBJECT) return false;
    ASN1_OBJECT *obj = d2i_ASN1_OBJECT(nullptr, &oidAt, long(oidContent + oidLen - oidAt));
    if (!obj) return false;
    out.md = EVP_get_digestbyobj(obj);
    ASN1_OBJECT_free(obj);
    const uchar *dig;
    long digLen;
    if (!derItem(d, dEnd, tag, dig, digLen) || tag != V_ASN1_OCTET_STRING) return false;
    out.digest = QByteArray(reinterpret_cast<const char *>(dig), int(digLen));
    return out.md != nullptr && EVP_MD_get_size(out.md) == digLen;
}

// The roots a signature is checked against: Windows' own lists of the roots it trusts
// for programs and for their timestamps (scripts/code-signing-roots.sh); a website's
// root says nothing about who made a program. Without them, the web's roots.
enum class Roots { Programs, Timestamps };

Store rootStore(Roots which)
{
    Store store(X509_STORE_new());
    if (!store) return store;
    const char *list = which == Roots::Programs ? "/usr/share/zirah/windows/code-signing-roots.pem"
                                                : "/usr/share/zirah/windows/timestamping-roots.pem";
    if (QFileInfo::exists(QString::fromLatin1(list)) && X509_STORE_load_file(store.get(), list) == 1) return store;
    X509_STORE_load_file(store.get(), "/etc/ssl/certs/ca-certificates.crt");
    X509_STORE_load_path(store.get(), "/etc/ssl/certs");
    return store;
}

QString nameOf(const X509_NAME *n)
{
    char buf[256] = {};
    if (X509_NAME_get_text_by_NID(const_cast<X509_NAME *>(n), NID_commonName, buf, sizeof buf) > 0) return cleanText(QString::fromUtf8(buf));
    if (X509_NAME_get_text_by_NID(const_cast<X509_NAME *>(n), NID_organizationName, buf, sizeof buf) > 0) return cleanText(QString::fromUtf8(buf));
    return {};
}

bool timeOf(const ASN1_TIME *t, time_t &out)
{
    struct tm tm = {};
    if (!t || !ASN1_TIME_to_tm(t, &tm)) return false;
    out = timegm(&tm);
    return true;
}

// The chain of @p cert to a root in @p store, now or at @p when (0 = now): 0 when fine, else the error
int verifyChain(X509_STORE *store, X509 *cert, STACK_OF(X509) *others, time_t when, int purpose)
{
    StoreCtx ctx(X509_STORE_CTX_new());
    if (!ctx || !X509_STORE_CTX_init(ctx.get(), store, cert, others)) return X509_V_ERR_UNSPECIFIED;
    X509_STORE_CTX_set_purpose(ctx.get(), purpose);
    if (when) X509_STORE_CTX_set_time(ctx.get(), 0, when);
    return X509_verify_cert(ctx.get()) == 1 ? 0 : X509_STORE_CTX_get_error(ctx.get());
}

ASN1_TYPE *unsignedAttribute(PKCS7_SIGNER_INFO *si, const char *oid)
{
    ASN1_OBJECT *want = OBJ_txt2obj(oid, 1);
    ASN1_TYPE *found = nullptr;
    for (int i = 0; want && i < sk_X509_ATTRIBUTE_num(si->unauth_attr); ++i) {
        X509_ATTRIBUTE *a = sk_X509_ATTRIBUTE_value(si->unauth_attr, i);
        if (OBJ_cmp(X509_ATTRIBUTE_get0_object(a), want) == 0) {
            found = X509_ATTRIBUTE_get0_type(a, 0);
            break;
        }
    }
    ASN1_OBJECT_free(want);
    return found;
}

// When it was signed, from a timestamp that checks out (RFC 3161, or the older
// PKCS #9 countersignature); 0 when there's none that does
time_t timestamp(PKCS7 *p7, PKCS7_SIGNER_INFO *si, bool &present)
{
    present = false;
    const ASN1_OCTET_STRING *signature = si->enc_digest;
    if (!signature) return 0;
    // RFC 3161 (Microsoft's 1.3.6.1.4.1.311.3.3.1)
    if (ASN1_TYPE *t = unsignedAttribute(si, "1.3.6.1.4.1.311.3.3.1"); t && t->type == V_ASN1_SEQUENCE) {
        present = true;
        // Read as CMS: Microsoft's tokens carry CMS's kinds of certificate set, which
        // PKCS #7 (and so OpenSSL's TS_ functions) can't read
        const uchar *p = t->value.sequence->data;
        std::unique_ptr<CMS_ContentInfo, Free<CMS_ContentInfo, CMS_ContentInfo_free>> token(
            d2i_CMS_ContentInfo(nullptr, &p, t->value.sequence->length));
        if (!token || OBJ_obj2nid(CMS_get0_eContentType(token.get())) != NID_id_smime_ct_TSTInfo) return 0;
        ASN1_OCTET_STRING **content = CMS_get0_content(token.get());
        if (!content || !*content) return 0;
        const uchar *q = (*content)->data;
        std::unique_ptr<TS_TST_INFO, Free<TS_TST_INFO, TS_TST_INFO_free>> info(d2i_TS_TST_INFO(nullptr, &q, (*content)->length));
        time_t when = 0;
        if (!info || !timeOf(TS_TST_INFO_get_time(info.get()), when)) return 0;
        // It stamps this signature: its imprint is the signature's digest
        TS_MSG_IMPRINT *imprint = TS_TST_INFO_get_msg_imprint(info.get());
        const ASN1_OBJECT *alg = nullptr;
        if (X509_ALGOR *a = imprint ? TS_MSG_IMPRINT_get_algo(imprint) : nullptr) X509_ALGOR_get0(&alg, nullptr, nullptr, a);
        const EVP_MD *md = alg ? EVP_get_digestbyobj(alg) : nullptr;
        const ASN1_OCTET_STRING *said = imprint ? TS_MSG_IMPRINT_get_msg(imprint) : nullptr;
        uchar computed[EVP_MAX_MD_SIZE];
        unsigned int n = 0;
        if (!md || !said || !EVP_Digest(signature->data, size_t(signature->length), computed, &n, md, nullptr)
            || int(n) != said->length || std::memcmp(computed, said->data, n) != 0)
            return 0;
        // Signed by a timestamping certificate of a root Windows trusts for timestamps, as
        // it was when it signed (they live a year or two; Windows checks them so too, as
        // the countersignature below is checked)
        Store store = rootStore(Roots::Timestamps);
        if (!store) return 0;
        X509_VERIFY_PARAM *param = X509_STORE_get0_param(store.get());
        if (!param) return 0;
        X509_VERIFY_PARAM_set_time(param, when);
        X509_VERIFY_PARAM_set_purpose(param, X509_PURPOSE_TIMESTAMP_SIGN);
        Bio out(BIO_new(BIO_s_mem()));
        return out && CMS_verify(token.get(), nullptr, store.get(), nullptr, out.get(), CMS_BINARY) == 1 ? when : 0;
    }
    // PKCS #9 countersignature: a signer info over the signature, signed by a certificate in the set
    if (ASN1_TYPE *t = unsignedAttribute(si, "1.2.840.113549.1.9.6"); t && t->type == V_ASN1_SEQUENCE) {
        present = true;
        const uchar *p = t->value.sequence->data;
        std::unique_ptr<PKCS7_SIGNER_INFO, Free<PKCS7_SIGNER_INFO, PKCS7_SIGNER_INFO_free>> cs(d2i_PKCS7_SIGNER_INFO(nullptr, &p, t->value.sequence->length));
        if (!cs || !cs->issuer_and_serial || !cs->digest_alg) return 0;
        const EVP_MD *md = EVP_get_digestbyobj(cs->digest_alg->algorithm);
        ASN1_OCTET_STRING *said = PKCS7_digest_from_attributes(cs->auth_attr);
        ASN1_TYPE *at = PKCS7_get_signed_attribute(cs.get(), NID_pkcs9_signingTime);
        X509 *tsa = X509_find_by_issuer_and_serial(p7->d.sign->cert, cs->issuer_and_serial->issuer, cs->issuer_and_serial->serial);
        if (!md || !said || !at || !tsa) return 0;
        uchar computed[EVP_MAX_MD_SIZE];
        unsigned int n = 0;
        if (!EVP_Digest(signature->data, size_t(signature->length), computed, &n, md, nullptr) || int(n) != said->length
            || std::memcmp(computed, said->data, n) != 0)
            return 0;
        uchar *attrs = nullptr;
        const int alen = ASN1_item_i2d(reinterpret_cast<ASN1_VALUE *>(cs->auth_attr), &attrs, ASN1_ITEM_rptr(PKCS7_ATTR_VERIFY));
        MdCtx mctx(EVP_MD_CTX_new());
        const bool ok = alen > 0 && mctx && EVP_DigestVerifyInit(mctx.get(), nullptr, md, nullptr, X509_get0_pubkey(tsa)) == 1
                        && EVP_DigestVerify(mctx.get(), cs->enc_digest->data, size_t(cs->enc_digest->length), attrs, size_t(alen)) == 1;
        OPENSSL_free(attrs);
        time_t when = 0;
        if (!ok || !timeOf(at->type == V_ASN1_UTCTIME ? at->value.utctime : at->value.generalizedtime, when)) return 0;
        Store store = rootStore(Roots::Timestamps);
        if (!store || verifyChain(store.get(), tsa, p7->d.sign->cert, when, X509_PURPOSE_ANY) != 0) return 0;
        return when;
    }
    return 0;
}

/** Checks a signature (DER PKCS#7) whose SpcIndirectDataContent must hold @p computed(md). */
Signature checkSignature(const QByteArray &der, const std::function<QByteArray(const EVP_MD *)> &computed)
{
    Signature sig;
    sig.state = QStringLiteral("bad");
    const uchar *p = reinterpret_cast<const uchar *>(der.constData());
    Pkcs7 p7(d2i_PKCS7(nullptr, &p, der.size()));
    Indirect ind;
    if (!p7 || !readIndirect(p7.get(), ind)) {
        sig.detail = QStringLiteral("not an Authenticode signature");
        return sig;
    }
    STACK_OF(PKCS7_SIGNER_INFO) *infos = PKCS7_get_signer_info(p7.get());
    PKCS7_SIGNER_INFO *si = infos && sk_PKCS7_SIGNER_INFO_num(infos) > 0 ? sk_PKCS7_SIGNER_INFO_value(infos, 0) : nullptr;
    X509 *signer = si && si->issuer_and_serial
                       ? X509_find_by_issuer_and_serial(p7->d.sign->cert, si->issuer_and_serial->issuer, si->issuer_and_serial->serial)
                       : nullptr;
    if (!signer) {
        sig.detail = QStringLiteral("no signing certificate");
        return sig;
    }
    sig.signer = nameOf(X509_get_subject_name(signer));
    sig.issuer = nameOf(X509_get_issuer_name(signer));
    // The file as it is now, against the digest that was signed
    if (computed(ind.md) != ind.digest) {
        sig.detail = QStringLiteral("the file's digest doesn't match the signed one");
        return sig;
    }
    // The signature over that digest
    Bio content(BIO_new_mem_buf(ind.signedBytes, int(ind.signedLength)));
    if (!content || PKCS7_verify(p7.get(), p7->d.sign->cert, nullptr, content.get(), nullptr, PKCS7_NOVERIFY | PKCS7_BINARY) != 1) {
        sig.detail = QStringLiteral("the signature doesn't verify");
        return sig;
    }
    // Who signed it: the chain to a root Zirah has, now or when it was timestamped
    sig.state = QStringLiteral("unknown");
    if ((X509_get_extension_flags(signer) & EXFLAG_XKUSAGE) && !(X509_get_extended_key_usage(signer) & XKU_CODE_SIGN)) {
        sig.detail = QStringLiteral("the certificate isn't for signing programs");
        return sig;
    }
    Store store = rootStore(Roots::Programs);
    if (!store) return sig;
    int err = verifyChain(store.get(), signer, p7->d.sign->cert, 0, X509_PURPOSE_ANY);
    bool present = false;
    const time_t when = timestamp(p7.get(), si, present);
    sig.timestamped = when != 0;
    if (err == X509_V_ERR_CERT_HAS_EXPIRED || err == X509_V_ERR_CERT_NOT_YET_VALID) {
        if (when) err = verifyChain(store.get(), signer, p7->d.sign->cert, when, X509_PURPOSE_ANY);
        else sig.detail = present ? QStringLiteral("expired; its timestamp doesn't check out") : QStringLiteral("expired, with no timestamp");
    }
    if (err == 0) {
        sig.state = QStringLiteral("good");
        sig.detail.clear();
    } else if (sig.detail.isEmpty()) {
        sig.detail = QString::fromUtf8(X509_verify_cert_error_string(err));
    }
    return sig;
}

// The PE's own Authenticode digest: everything but the checksum, the security
// directory's entry and the certificates themselves
QByteArray peDigest(Reader &r, const Pe &pe, qint64 certAt, const EVP_MD *md)
{
    MdCtx ctx(EVP_MD_CTX_new());
    if (!ctx || !md || EVP_DigestInit_ex(ctx.get(), md, nullptr) != 1) return {};
    auto take = [&](const char *p, qint64 n) { EVP_DigestUpdate(ctx.get(), p, size_t(n)); };
    if (!r.feed(0, pe.checksumAt, take) || !r.feed(pe.checksumAt + 4, pe.securityEntryAt - pe.checksumAt - 4, take)
        || !r.feed(pe.securityEntryAt + 8, certAt - pe.securityEntryAt - 8, take))
        return {};
    uchar out[EVP_MAX_MD_SIZE];
    unsigned int n = 0;
    if (EVP_DigestFinal_ex(ctx.get(), out, &n) != 1) return {};
    return QByteArray(reinterpret_cast<const char *>(out), int(n));
}

Signature peSignature(Reader &r, const Pe &pe)
{
    Signature none;
    if (pe.ndirs <= 4 || !pe.dirVa[4] || pe.dirSize[4] < 8) return none;
    const qint64 at = pe.dirVa[4];   // a file offset, not an address
    const qint64 size = pe.dirSize[4];
    Signature bad;
    bad.state = QStringLiteral("bad");
    if (at < pe.securityEntryAt + 8 || at + size > r.size() || size > kMaxCertBytes) {
        bad.detail = QStringLiteral("the certificate table is outside the file");
        return bad;
    }
    const quint32 len = r.u32(at);
    const quint16 revision = r.u16(at + 4), type = r.u16(at + 6);
    if (len < 8 || len > size || type != 2 || (revision != 0x200 && revision != 0x100)) {
        bad.detail = QStringLiteral("not a PKCS#7 certificate");
        return bad;
    }
    return checkSignature(r.read(at + 8, len - 8), [&](const EVP_MD *md) { return peDigest(r, pe, at, md); });
}

// An MSI's digest: every stream's bytes, each storage's children in the order of
// their raw names, then the storage's class (as signtool and osslsigncode do)
bool msiHash(Cfb &cfb, int storage, EVP_MD_CTX *ctx, bool root, int depth = 0)
{
    if (depth > 8) return false;
    QList<int> kids = cfb.children(storage);
    std::sort(kids.begin(), kids.end(), [&](int a, int b) {
        const QByteArray &x = cfb.entries().at(a).rawName, &y = cfb.entries().at(b).rawName;
        const int n = int(std::min(x.size(), y.size()));
        const int c = std::memcmp(x.constData(), y.constData(), size_t(n));
        return c != 0 ? c < 0 : x.size() < y.size();
    });
    for (const int k : std::as_const(kids)) {
        const Cfb::Entry &e = cfb.entries().at(k);
        if (root && (e.name == QLatin1String("\005DigitalSignature") || e.name == QLatin1String("\005MsiDigitalSignatureEx"))) continue;
        if (e.type == 2) {
            if (!cfb.feed(k, [&](const char *p, qint64 n) { EVP_DigestUpdate(ctx, p, size_t(n)); })) return false;
        } else if (e.type == 1) {
            if (!msiHash(cfb, k, ctx, false, depth + 1)) return false;
        }
    }
    const QByteArray clsid = cfb.entries().at(storage).clsid;
    EVP_DigestUpdate(ctx, clsid.constData(), size_t(clsid.size()));
    return true;
}

Signature msiSignature(Cfb &cfb)
{
    const int i = cfb.find(QStringLiteral("\005DigitalSignature"));
    if (i < 0) return {};
    if (cfb.find(QStringLiteral("\005MsiDigitalSignatureEx")) >= 0) {
        // Signed with its metadata too, which Zirah doesn't hash yet
        Signature s = checkSignature(cfb.stream(i, kMaxCertBytes), [](const EVP_MD *) { return QByteArray(); });
        if (s.state == QLatin1String("bad")) s.state = QStringLiteral("unknown");
        s.detail = QStringLiteral("signed with MsiDigitalSignatureEx");
        return s;
    }
    return checkSignature(cfb.stream(i, kMaxCertBytes), [&](const EVP_MD *md) {
        MdCtx ctx(EVP_MD_CTX_new());
        if (!ctx || EVP_DigestInit_ex(ctx.get(), md, nullptr) != 1 || !msiHash(cfb, 0, ctx.get(), true)) return QByteArray();
        uchar out[EVP_MAX_MD_SIZE];
        unsigned int n = 0;
        if (EVP_DigestFinal_ex(ctx.get(), out, &n) != 1) return QByteArray();
        return QByteArray(reinterpret_cast<const char *>(out), int(n));
    });
}

// ---- what made it --------------------------------------------------------------------
QString installerOf(Reader &r, const Pe &pe, const QList<Res> &res, const QHash<QString, QString> &strings)
{
    for (const Section &s : pe.sections)
        if (s.name == ".wixburn") return QStringLiteral("wix");
    QByteArray manifest;
    for (const Res &x : res) {
        if (x.type == RT_MANIFEST && x.typeName.isEmpty()) {
            manifest = resourceData(r, pe, x, kMaxManifestBytes);
            break;
        }
    }
    QString versionText;
    for (auto it = strings.begin(); it != strings.end(); ++it) versionText += it.value() + u'\n';
    // NSIS: its first header ("NullsoftInst") at a 512-byte boundary where the image ends
    const qint64 start = (pe.overlay + 511) & ~qint64(511);
    for (qint64 at = start; at < start + 64 * 1024 && at + 20 <= r.size(); at += 512)
        if (r.read(at + 4, 16) == QByteArray("\xef\xbe\xad\xdeNullsoftInst", 16)) return QStringLiteral("nsis");
    if (manifest.contains("Nullsoft.NSIS")) return QStringLiteral("nsis");
    // Inno Setup: its loader's offset table (RCDATA 11111, "rDlPtS"), older ones at 0x30
    for (const Res &x : res)
        if (x.type == RT_RCDATA && x.typeName.isEmpty() && x.id == 11111 && resourceHead(r, pe, x, 6) == "rDlPtS") return QStringLiteral("inno");
    if (r.read(0x30, 4) == "Inno" || manifest.contains("JR.Inno.Setup") || versionText.contains(QLatin1String("Inno Setup"))) return QStringLiteral("inno");
    // Squirrel: Setup.exe keeps the app's package as a "DATA" resource (a zip)
    for (const Res &x : res) {
        if (x.typeName.compare(QLatin1String("DATA"), Qt::CaseInsensitive) == 0 && resourceHead(r, pe, x, 2) == "PK") return QStringLiteral("squirrel");
        if (x.typeName.contains(QLatin1String("SQUIRREL"), Qt::CaseInsensitive) || x.name.contains(QLatin1String("SQUIRREL"), Qt::CaseInsensitive))
            return QStringLiteral("squirrel");
    }
    if (versionText.contains(QLatin1String("Squirrel"), Qt::CaseInsensitive) && !strings.contains(QStringLiteral("SquirrelAwareVersion")))
        return QStringLiteral("squirrel");
    const QByteArray overlay = pe.overlay < r.size() ? r.read(pe.overlay, 64 * 1024) : QByteArray();
    if (versionText.contains(QLatin1String("InstallShield"), Qt::CaseInsensitive) || manifest.contains("InstallShield")
        || overlay.left(4096).contains("InstallShield") || overlay.left(4096).contains("ISSetupStream"))
        return QStringLiteral("installshield");
    // 7-Zip SFX: a 7z archive (perhaps after its install settings) where the image ends
    if (overlay.contains(QByteArray("7z\xbc\xaf\x27\x1c", 6)) || overlay.contains(";!@Install@!UTF-8!")) return QStringLiteral("7zip");
    return {};
}

// ---- the verdict ---------------------------------------------------------------------
QString hostCpu(const QString &given)
{
    if (!given.isEmpty()) return given;
    const QString cpu = QSysInfo::currentCpuArchitecture();
    return cpu == QLatin1String("i386") ? QStringLiteral("x86_64") : cpu;
}

void refuse(Facts &f, const char *code, const QString &why)
{
    if (f.verdict == QLatin1String("refused")) return;   // the first reason stands
    f.verdict = QStringLiteral("refused");
    f.refusal = QString::fromLatin1(code);
    f.why = why;
}

void judge(Facts &f, const QString &host)
{
    const QString fileName = QFileInfo(f.path).fileName();
    const QString suffix = QFileInfo(f.path).suffix().toLower();
    const QString words = QStringList{fileName, f.version.product, f.version.description, f.version.originalFilename,
                                      f.version.internalName, f.version.company, f.shortcut.target, f.shortcut.description}
                              .join(u'\n').toLower();
    if (f.kind.isEmpty()) {
        refuse(f, "notwindows", tr("This isn’t a Windows program."));
        return;
    }
    if (f.kind == QLatin1String("msix")) {
        refuse(f, "msix", tr("This is a Microsoft Store package, made only for Windows’ own store. "
                             "Look for the ordinary program (an .exe or .msi) on its maker’s website, or for the app in Zirah Store."));
        return;
    }
    // Kernel anti-cheat: needs the inside of Windows
    static const QStringList antiCheat{
        QStringLiteral("easyanticheat"), QStringLiteral("easy anti-cheat"), QStringLiteral("battleye"), QStringLiteral("beservice"),
        QStringLiteral("riot vanguard"), QStringLiteral("vgk.sys"), QStringLiteral("vgc.exe"), QStringLiteral("valorant"),
        QStringLiteral("faceit"), QStringLiteral("nprotect"), QStringLiteral("gameguard"), QStringLiteral("xigncode"),
        QStringLiteral("anticheatexpert"), QStringLiteral("anti-cheat expert"), QStringLiteral("ace-base"), QStringLiteral("sguard64"),
        QStringLiteral("eaanticheat"), QStringLiteral("ea anticheat"), QStringLiteral("mhyprot")};
    for (const QString &w : antiCheat) {
        if (words.contains(w)) {
            refuse(f, "anticheat", tr("Its anti-cheat needs the inside of Windows, so it can’t run here."));
            return;
        }
    }
    static const QRegularExpression driverWords(QStringLiteral("(^|[^a-z])drivers?([^a-z]|$)"));
    const QString driverWhy = tr("This is a driver for Windows itself. Windows apps on Zirah run programs, not drivers. "
                                 "Zirah may already support this hardware: see Control Panel › Hardware.");
    if (f.subsystem == QLatin1String("native") || suffix == QLatin1String("sys")
        || (f.kind != QLatin1String("lnk") && driverWords.match(QStringList{fileName, f.version.product, f.version.description}.join(u'\n').toLower()).hasMatch())) {
        refuse(f, "driver", driverWhy);
        return;
    }
    if (f.subsystem == QLatin1String("efi")) {
        refuse(f, "efi", tr("This is part of a computer’s start-up (an EFI program), not a Windows program."));
        return;
    }
    if (f.sixteenBit) {
        refuse(f, "16bit", tr("This program was made for DOS or the first versions of Windows, more than 25 years ago. "
                              "Windows apps on Zirah run 32-bit and 64-bit programs."));
        return;
    }
    if (f.dll) {
        refuse(f, "dll", tr("This is a part of a Windows program (a library), not a program you start. Open the program it came with."));
        return;
    }
    if (f.kind == QLatin1String("exe") && f.arch.isEmpty()) {
        refuse(f, "damaged", tr("This Windows program is damaged, perhaps not fully downloaded, so it can’t run."));
        return;
    }
    if ((f.arch == QLatin1String("arm64") || f.arch == QLatin1String("arm64ec")) && host != QLatin1String("arm64")) {
        refuse(f, "arm64", tr("This is made for Windows on ARM computers, so it can’t run on this computer. Look for its version for Intel and AMD PCs (x64)."));
        return;
    }
    if (f.arch == QLatin1String("other")) {
        refuse(f, "arch", tr("This is made for another kind of computer, so it can’t run here."));
        return;
    }
    if (f.signature.state == QLatin1String("bad")) {
        const QString who = f.signature.signer.isEmpty() ? tr("its maker") : f.signature.signer;
        refuse(f, "tampered", tr("It was changed after %1 signed it, so Zirah won’t run it. Download it again from its maker’s website.").arg(who));
    }
}

void finish(Facts &f, const QString &host)
{
    const QFileInfo fi(f.path);
    f.publisher = tidyCompany(f.version.company);
    f.versionText = f.version.productVersion;
    QString name = f.kind == QLatin1String("lnk") || f.kind == QLatin1String("bat") ? fi.completeBaseName() : f.version.product;
    // Installers often say only "Setup"; their description says more
    static const QRegularExpression generic(QStringLiteral("^(setup|installer|install|setup launcher|self-extracting archive)$"), QRegularExpression::CaseInsensitiveOption);
    if (name.isEmpty() || generic.match(name).hasMatch()) name = f.version.description.isEmpty() ? name : f.version.description;
    if (name.isEmpty() || generic.match(name).hasMatch()) {
        name = f.kind == QLatin1String("lnk") || f.kind == QLatin1String("bat") ? fi.completeBaseName() : zirah::guessAppName(fi.fileName());
    }
    f.name = cleanText(name);
    if (f.arch == QLatin1String("x86_64") || f.arch == QLatin1String("arm64") || f.arch == QLatin1String("arm64ec")) f.bits = 64;
    else if (f.arch == QLatin1String("i386")) f.bits = 32;
    const QString said = QStringList{fi.fileName(), f.version.description, f.version.product, f.version.originalFilename, f.version.internalName}.join(u'\n');
    static const QRegularExpression setup(QStringLiteral("setup|install"), QRegularExpression::CaseInsensitiveOption);
    f.setupLike = setup.match(said).hasMatch();
    if (f.kind == QLatin1String("exe") && f.installer.isEmpty())
        f.installer = f.subsystem == QLatin1String("gui") && !f.setupLike && !f.dll ? QStringLiteral("portable") : QStringLiteral("unknown");
    // An installer's own program is nearly always 32-bit whatever it installs: what it
    // installs is told by its name ("…x64.exe"), or not known
    if (f.kind == QLatin1String("exe") && (f.installer != QLatin1String("portable") && (f.installer != QLatin1String("unknown") || f.setupLike))) {
        static const QRegularExpression b64(QStringLiteral("x64|amd64|win64|x86[_-]64|64[- ]?bit|arm64"), QRegularExpression::CaseInsensitiveOption);
        static const QRegularExpression b32(QStringLiteral("\\bx86\\b|win32|i[36]86|32[- ]?bit"), QRegularExpression::CaseInsensitiveOption);
        f.bits = b64.match(said).hasMatch() ? 64 : b32.match(said).hasMatch() ? 32 : f.bits == 64 ? 64 : 0;
    }
    if (f.installer.isEmpty()) f.installer = QStringLiteral("unknown");
    judge(f, host);
}

void readExe(Facts &f, Reader &r, Check check)
{
    const quint32 lfanew = r.u32(0x3c);
    const QByteArray sig = lfanew >= 0x40 ? r.read(lfanew, 4) : QByteArray();
    if (sig != QByteArray("PE\0\0", 4)) {   // NE (Windows 3.x), LE/LX (VxDs, OS/2) or DOS only
        f.sixteenBit = true;
        f.arch = QStringLiteral("i386");
        f.subsystem = QStringLiteral("other");
        return;
    }
    const Pe pe = readPe(r);
    if (!pe.ok) return;   // damaged: no arch, refused as such
    switch (pe.machine) {
    case 0x14c: f.arch = QStringLiteral("i386"); break;
    case 0x8664: f.arch = QStringLiteral("x86_64"); break;
    case 0xaa64: case 0xa64e: f.arch = QStringLiteral("arm64"); break;
    case 0xa641: f.arch = QStringLiteral("arm64ec"); break;
    default: f.arch = QStringLiteral("other"); break;
    }
    // ARM64EC programs say x86-64 in the header; their load configuration has CHPE metadata
    if (pe.machine == 0x8664 && pe.ndirs > 10 && pe.dirVa[10]) {
        const qint64 lc = pe.offsetOf(pe.dirVa[10]);
        if (lc >= 0 && r.u32(lc) >= 0xd0 && (r.u32(lc + 0xc8) || r.u32(lc + 0xcc))) f.arch = QStringLiteral("arm64ec");
    }
    switch (pe.subsystem) {
    case 1: f.subsystem = QStringLiteral("native"); break;
    case 2: f.subsystem = QStringLiteral("gui"); break;
    case 3: f.subsystem = QStringLiteral("console"); break;
    case 10: case 11: case 12: case 13: f.subsystem = QStringLiteral("efi"); break;
    default: f.subsystem = QStringLiteral("other"); break;
    }
    f.dll = (pe.characteristics & 0x2000) && pe.subsystem != 1;
    f.dotnet = pe.ndirs > 14 && pe.dirVa[14] && pe.dirSize[14];
    const QList<Res> res = readResources(r, pe);
    QHash<QString, QString> strings;
    for (const Res &x : res) {
        if (x.type == RT_VERSION && x.typeName.isEmpty()) {
            f.version = parseVersion(resourceData(r, pe, x, kMaxVersionBytes), &strings);
            break;
        }
    }
    f.icon = iconFromPe(r, pe, res, 0, 256);
    if (f.icon.width() > 256 || f.icon.height() > 256) f.icon = fitted(f.icon, 256);
    f.installer = installerOf(r, pe, res, strings);
    if (check == Check::Signature) {
        f.signature = peSignature(r, pe);
    } else if (pe.ndirs > 4 && pe.dirVa[4] && pe.dirSize[4]) {
        f.signature.state = QStringLiteral("unknown");
        f.signature.detail = QStringLiteral("not checked yet");
    }
}

void readMsiFacts(Facts &f, Reader &r, Check check)
{
    Cfb cfb(r);
    if (!cfb.open()) return;
    const Msi msi = readMsi(cfb);
    f.installer = QStringLiteral("msi");
    f.version.product = cleanText(msi.properties.value(QStringLiteral("ProductName")));
    if (f.version.product.isEmpty()) f.version.product = msi.summary.value(3).toString();
    f.version.company = cleanText(msi.properties.value(QStringLiteral("Manufacturer")));
    if (f.version.company.isEmpty()) f.version.company = msi.summary.value(4).toString();
    f.version.productVersion = tidyVersion(msi.properties.value(QStringLiteral("ProductVersion")));
    f.version.comments = msi.summary.value(6).toString();
    f.msiTemplate = msi.summary.value(7).toString();
    f.msiCreator = msi.summary.value(18).toString();
    const QString platform = f.msiTemplate.section(u';', 0, 0).trimmed().toLower();
    if (platform.isEmpty() || platform == QLatin1String("intel")) f.arch = QStringLiteral("i386");
    else if (platform == QLatin1String("x64") || platform == QLatin1String("amd64")) f.arch = QStringLiteral("x86_64");
    else if (platform == QLatin1String("arm64")) f.arch = QStringLiteral("arm64");
    else f.arch = QStringLiteral("other");   // Intel64 (Itanium), Arm
    f.icon = msiIcon(cfb, msi, 256);
    if (f.icon.width() > 256 || f.icon.height() > 256) f.icon = fitted(f.icon, 256);
    if (check == Check::Signature) {
        f.signature = msiSignature(cfb);
    } else if (cfb.find(QStringLiteral("\005DigitalSignature")) >= 0) {
        f.signature.state = QStringLiteral("unknown");
        f.signature.detail = QStringLiteral("not checked yet");
    }
}

// MSIX and AppX: zips with AppxManifest.xml (bundles: AppxBundleManifest.xml); the names are in the central directory at the end
bool isStorePackage(Reader &r)
{
    const QByteArray tail = r.read(std::max<qint64>(0, r.size() - 256 * 1024), 256 * 1024);
    return tail.contains("AppxManifest.xml") || tail.contains("AppxBundleManifest.xml") || tail.contains("AppxBlockMap.xml");
}
}   // namespace

// ---- public ----------------------------------------------------------------------------
QVariantMap Signature::toMap() const
{
    return {{QStringLiteral("state"), state}, {QStringLiteral("signer"), signer}, {QStringLiteral("issuer"), issuer},
            {QStringLiteral("timestamped"), timestamped}, {QStringLiteral("detail"), detail}};
}

QJsonObject Facts::toJson() const
{
    QJsonObject o{{QStringLiteral("kind"), kind},
                  {QStringLiteral("arch"), arch},
                  {QStringLiteral("bits"), bits},
                  {QStringLiteral("subsystem"), subsystem},
                  {QStringLiteral("dotnet"), dotnet},
                  {QStringLiteral("name"), name},
                  {QStringLiteral("product"), version.product},
                  {QStringLiteral("company"), version.company},
                  {QStringLiteral("publisher"), publisher},
                  {QStringLiteral("version"), versionText},
                  {QStringLiteral("description"), version.description},
                  {QStringLiteral("originalFilename"), version.originalFilename},
                  {QStringLiteral("installer"), installer},
                  {QStringLiteral("setupLike"), setupLike},
                  {QStringLiteral("signed"), QJsonObject::fromVariantMap(signature.toMap())},
                  {QStringLiteral("verdict"), verdict},
                  {QStringLiteral("refusal"), refusal},
                  {QStringLiteral("why"), why},
                  {QStringLiteral("hasIcon"), !icon.isNull()}};
    if (kind == QLatin1String("lnk"))
        o.insert(QStringLiteral("shortcut"), QJsonObject{{QStringLiteral("target"), shortcut.target}, {QStringLiteral("arguments"), shortcut.arguments},
                                                         {QStringLiteral("workingDir"), shortcut.workingDir}, {QStringLiteral("iconLocation"), shortcut.iconLocation},
                                                         {QStringLiteral("iconIndex"), shortcut.iconIndex}, {QStringLiteral("description"), shortcut.description},
                                                         {QStringLiteral("relativePath"), shortcut.relativePath}});
    if (kind == QLatin1String("msi")) {
        o.insert(QStringLiteral("msiTemplate"), msiTemplate);
        o.insert(QStringLiteral("msiCreator"), msiCreator);
    }
    return o;
}

QString kindOf(const QString &path) { return zirah::windowsProgramKind(path); }

Facts read(const QString &path, Check check, const QString &hostArch)
{
    Facts f;
    f.path = QFileInfo(path).absoluteFilePath();
    f.kind = kindOf(path);
    Reader r(path);
    if (!f.kind.isEmpty() && f.kind != QLatin1String("bat") && !r.ok()) f.kind.clear();
    if (f.kind == QLatin1String("exe")) {
        readExe(f, r, check);
    } else if (f.kind == QLatin1String("msi")) {
        readMsiFacts(f, r, check);
    } else if (f.kind == QLatin1String("lnk")) {
        f.shortcut = parseShortcut(r.read(0, 64 * 1024));
        f.version.description = f.shortcut.description;
    } else if (f.kind == QLatin1String("msix")) {
        if (!isStorePackage(r)) f.kind.clear();
    }
    finish(f, hostCpu(hostArch));
    return f;
}

QImage icon(const QString &exePath, int index, int size)
{
    Reader r(exePath);
    if (!r.ok()) return {};
    const QByteArray head = r.read(0, 6);
    if (head.startsWith(QByteArray("\0\0\1\0", 4))) return fitted(iconFromIco(r.read(0, 16 * 1024 * 1024), size), size);
    if (!head.startsWith("MZ")) return {};
    const Pe pe = readPe(r);
    if (!pe.ok) return {};
    return fitted(iconFromPe(r, pe, readResources(r, pe), index, size), size);
}

Shortcut readShortcut(const QString &lnkPath)
{
    Reader r(lnkPath);
    if (!r.ok() || zirah::windowsProgramKind(lnkPath) != QLatin1String("lnk")) return {};
    return parseShortcut(r.read(0, 64 * 1024));
}

VersionInfo readVersion(const QString &exePath)
{
    Reader r(exePath);
    if (!r.ok() || r.read(0, 2) != "MZ") return {};
    const Pe pe = readPe(r);
    if (!pe.ok) return {};
    for (const Res &x : readResources(r, pe))
        if (x.type == RT_VERSION && x.typeName.isEmpty()) return parseVersion(resourceData(r, pe, x, kMaxVersionBytes));
    return {};
}

namespace
{
Imports importsOf(Reader &r)
{
    Imports out;
    if (!r.ok() || r.read(0, 2) != "MZ") return out;
    const Pe pe = readPe(r);
    if (!pe.ok) return out;
    out.ok = true;
    out.bits = pe.plus ? 64 : 32;
    if (pe.ndirs <= 1 || !pe.dirVa[1]) return out;
    qint64 at = pe.offsetOf(pe.dirVa[1]);
    // IMAGE_IMPORT_DESCRIPTOR: 20 bytes each, the library's name at +12, ended by one of zeros
    for (int i = 0; at >= 0 && i < 512; ++i, at += 20) {
        const QByteArray d = r.read(at, 20);
        if (d.size() < 20 || d == QByteArray(20, '\0')) break;
        const qint64 nameAt = pe.offsetOf(le32(d, 12));
        if (nameAt < 0) continue;
        QByteArray name = r.read(nameAt, 256);
        const qsizetype nul = name.indexOf('\0');
        if (nul <= 0) continue;
        name.truncate(nul);
        bool plain = true;
        for (const char c : std::as_const(name)) plain = plain && uchar(c) > 0x20 && uchar(c) < 0x7f && c != '/' && c != '\\';
        const QString n = QString::fromLatin1(name);
        if (plain && !out.dlls.contains(n, Qt::CaseInsensitive)) out.dlls << n;
    }
    return out;
}
}   // namespace

Imports readImports(const QString &path)
{
    Reader r(path);
    return importsOf(r);
}

Imports readImports(const QByteArray &data)
{
    Reader r(data);
    return importsOf(r);
}
}   // namespace peinfo
