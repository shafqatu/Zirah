#include "dictd.h"

#include "textfold.h"

#include <QFile>
#include <QFileInfo>

#include <algorithm>
#include <cstring>
#include <zlib.h>

namespace dict
{

namespace
{
// dictd's numbers: base 64, most significant digit first
qint64 b64(const char *s, int n)
{
    static const char *alphabet = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    qint64 v = 0;
    for (int i = 0; i < n; ++i) {
        const char *p = std::strchr(alphabet, s[i]);
        if (!p || !*p) return -1;
        v = v * 64 + (p - alphabet);
    }
    return v;
}

QByteArray inflateAll(const QByteArray &in, int windowBits, qint64 expect = 0)
{
    z_stream z{};
    if (inflateInit2(&z, windowBits) != Z_OK) return {};
    QByteArray out;
    out.reserve(expect > 0 ? int(expect) : in.size() * 3);
    z.next_in = reinterpret_cast<Bytef *>(const_cast<char *>(in.constData()));
    z.avail_in = uInt(in.size());
    char buf[65536];
    int r = Z_OK;
    do {
        z.next_out = reinterpret_cast<Bytef *>(buf);
        z.avail_out = sizeof buf;
        r = inflate(&z, Z_NO_FLUSH);
        if (r != Z_OK && r != Z_STREAM_END && r != Z_BUF_ERROR) break;
        out.append(buf, int(sizeof buf - z.avail_out));
        if (r == Z_BUF_ERROR && z.avail_in == 0) break;   // a dictzip chunk: no end marker
    } while (r != Z_STREAM_END && (z.avail_in > 0 || z.avail_out == 0));
    inflateEnd(&z);
    return out;
}

bool isMeta(const QByteArray &headword)
{
    return headword.startsWith("00-") || headword.startsWith("00database");
}
}   // namespace

// ---- The text -------------------------------------------------------------------

bool DictText::open(const QString &path)
{
    m_file.setFileName(path);
    if (!m_file.open(QIODevice::ReadOnly)) return false;
    const QByteArray head = m_file.read(12);
    if (head.size() < 10 || uchar(head[0]) != 0x1f || uchar(head[1]) != 0x8b) {
        // Not compressed: read straight from the file
        m_file.seek(0);
        return true;
    }
    const uchar flags = uchar(head[3]);
    qint64 pos = 10;
    if (flags & 0x04) {   // FEXTRA
        const QByteArray xl = m_file.read(2);
        const int xlen = uchar(xl[0]) | (uchar(xl[1]) << 8);
        const QByteArray extra = m_file.read(xlen);
        pos += 2 + xlen;
        // Subfields: SI1 SI2 LEN(2) data; dictzip's is "RA"
        for (int i = 0; i + 4 <= extra.size();) {
            const int len = uchar(extra[i + 2]) | (uchar(extra[i + 3]) << 8);
            if (extra[i] == 'R' && extra[i + 1] == 'A' && i + 4 + len <= extra.size() && len >= 6) {
                const uchar *d = reinterpret_cast<const uchar *>(extra.constData()) + i + 4;
                m_chunkLength = d[2] | (d[3] << 8);
                const int count = d[4] | (d[5] << 8);
                if (6 + count * 2 <= len && m_chunkLength > 0) {
                    m_chunkSize.reserve(count);
                    for (int c = 0; c < count; ++c) m_chunkSize.push_back(d[6 + c * 2] | (d[7 + c * 2] << 8));
                    m_chunked = true;
                }
            }
            i += 4 + len;
        }
    }
    m_file.seek(pos);
    auto skipString = [&] {
        char c = 1;
        while (m_file.getChar(&c) && c) ++pos;
        ++pos;
    };
    if (flags & 0x08) skipString();   // FNAME
    if (flags & 0x10) skipString();   // FCOMMENT
    if (flags & 0x02) pos += 2;       // FHCRC
    if (m_chunked) {
        qint64 at = pos;
        for (int size : m_chunkSize) {
            m_chunkStart.push_back(at);
            at += size;
        }
        return true;
    }
    // Plain gzip: unpack all of it once
    m_file.seek(0);
    m_whole = inflateAll(m_file.readAll(), 16 + MAX_WBITS);
    m_file.close();
    return !m_whole.isEmpty();
}

QByteArray DictText::chunk(int i)
{
    for (const Cached &c : m_cache)
        if (c.index == i) return c.data;
    if (i < 0 || i >= int(m_chunkStart.size())) return {};
    m_file.seek(m_chunkStart[size_t(i)]);
    const QByteArray packed = m_file.read(m_chunkSize[size_t(i)]);
    QByteArray data = inflateAll(packed, -MAX_WBITS, m_chunkLength);
    if (m_cache.size() >= 8) m_cache.erase(m_cache.begin());
    m_cache.push_back({i, data});
    return data;
}

QByteArray DictText::read(qint64 offset, qint64 length)
{
    if (offset < 0 || length <= 0 || length > 16 * 1024 * 1024) return {};
    if (!m_whole.isEmpty()) return m_whole.mid(offset, length);
    if (!m_chunked) {
        if (!m_file.isOpen() || !m_file.seek(offset)) return {};
        return m_file.read(length);
    }
    QByteArray out;
    const qint64 first = offset / m_chunkLength, last = (offset + length - 1) / m_chunkLength;
    for (qint64 c = first; c <= last; ++c) {
        const QByteArray data = chunk(int(c));
        if (data.isEmpty()) return {};
        const qint64 from = c == first ? offset - c * m_chunkLength : 0;
        out.append(data.mid(from));
    }
    return out.left(length);
}

// ---- The index ------------------------------------------------------------------

std::string foldKey(const QString &word)
{
    QString folded = word.toCaseFolded();
    // Arabic-script letters written more than one way are one letter, and
    // vowel marks go (src/common/textfold.h): ي ى ی, ك ک, ه ة ہ, آ أ ا …
    // Latin accents stay: Spanish año isn't ano.
    for (const QChar c : std::as_const(folded))
        if (c.unicode() >= 0x0600 && c.unicode() <= 0x06FF) {
            QString arabic;
            for (const QChar d : folded.normalized(QString::NormalizationForm_KD))
                if (d.unicode() >= 0x0600 && d.unicode() <= 0x06FF) {
                    const char32_t f = zirah::detail::foldLetter(d.unicode());
                    if (f && !zirah::detail::foldDropped(d.unicode())) arabic += QChar(char16_t(f));
                } else {
                    arabic += d;
                }
            folded = arabic.normalized(QString::NormalizationForm_C);
            break;
        }
    QString out;
    out.reserve(folded.size());
    bool space = false;
    for (const QChar c : std::as_const(folded)) {
        if (c.isLetterOrNumber()) {
            if (space && !out.isEmpty()) out.append(u' ');
            space = false;
            out.append(c);
        } else if (c.isSpace() || c == u'_') {
            space = true;
        }
    }
    return out.toStdString();
}

QByteArray readFile(const QString &path)
{
    QFile f(path);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray data = f.readAll();
    if (data.size() > 2 && uchar(data[0]) == 0x1f && uchar(data[1]) == 0x8b) return inflateAll(data, 16 + MAX_WBITS);
    return data;
}

bool Dictd::open(const QString &base)
{
    m_base = base;
    // NAME.index, or gzipped (Zirah's Urdu and Pashto: NAME.index.gz)
    m_index = readFile(base + QStringLiteral(".index"));
    if (m_index.isEmpty()) m_index = readFile(base + QStringLiteral(".index.gz"));
    if (m_index.isEmpty()) return false;
    m_text = std::make_unique<DictText>();
    if (!m_text->open(base + QStringLiteral(".dict.dz")) && !m_text->open(base + QStringLiteral(".dict"))) return false;

    m_entries.reserve(size_t(m_index.count('\n')) + 1);
    bool sorted = true;
    const char *d = m_index.constData();
    const qsizetype n = m_index.size();
    for (qsizetype start = 0; start < n;) {
        qsizetype end = m_index.indexOf('\n', start);
        if (end < 0) end = n;
        const qsizetype tab = m_index.indexOf('\t', start);
        if (tab > start && tab < end) {
            const QByteArray head = QByteArray::fromRawData(d + start, tab - start);
            Entry e{isMeta(head) ? std::string("\x01") + head.toStdString() : foldKey(QString::fromUtf8(head)), quint32(start)};
            if (!m_entries.empty() && e.key < m_entries.back().key) sorted = false;
            m_entries.push_back(std::move(e));
        }
        start = end + 1;
    }
    if (!sorted)
        std::stable_sort(m_entries.begin(), m_entries.end(), [](const Entry &a, const Entry &b) { return a.key < b.key; });
    m_open = !m_entries.empty();
    return m_open;
}

Dictd::Hit Dictd::hitAt(const Entry &e) const
{
    Hit h;
    const qsizetype start = e.line;
    qsizetype end = m_index.indexOf('\n', start);
    if (end < 0) end = m_index.size();
    const QList<QByteArray> parts = m_index.mid(start, end - start).split('\t');
    if (parts.size() < 3) return h;
    h.headword = QString::fromUtf8(parts[0]);
    h.offset = b64(parts[1].constData(), int(parts[1].size()));
    h.length = b64(parts[2].constData(), int(parts[2].size()));
    return h;
}

std::vector<Dictd::Entry>::const_iterator Dictd::lowerBound(const std::string &key) const
{
    return std::lower_bound(m_entries.begin(), m_entries.end(), key, [](const Entry &e, const std::string &k) { return e.key < k; });
}

QList<Dictd::Hit> Dictd::find(const QString &word) const
{
    QList<Hit> out;
    const std::string key = foldKey(word);
    if (key.empty()) return out;
    for (auto it = lowerBound(key); it != m_entries.end() && it->key == key; ++it) {
        Hit h = hitAt(*it);
        if (h.offset >= 0 && h.length > 0) out.append(h);
    }
    return out;
}

QStringList Dictd::startingWith(const QString &prefix, int limit) const
{
    QStringList out;
    const std::string key = foldKey(prefix);
    if (key.empty()) return out;
    QString last;
    for (auto it = lowerBound(key); it != m_entries.end() && out.size() < limit; ++it) {
        if (it->key.compare(0, key.size(), key) != 0) break;
        const qsizetype start = it->line;
        const qsizetype tab = m_index.indexOf('\t', start);
        const QString head = QString::fromUtf8(m_index.constData() + start, tab - start);
        if (head.compare(last, Qt::CaseInsensitive) == 0) continue;
        last = head;
        out.append(head);
    }
    return out;
}

QString Dictd::text(const Hit &hit)
{
    if (!m_text) return {};
    const QByteArray raw = m_text->read(hit.offset, hit.length);
    QString s = QString::fromUtf8(raw);
    if (s.contains(QChar::ReplacementCharacter)) s = QString::fromLatin1(raw);   // a few old bytes in GCIDE
    return s;
}

QStringList Dictd::texts(const QString &word)
{
    QStringList out;
    QList<qint64> seen;
    for (const Hit &h : find(word)) {
        if (seen.contains(h.offset)) continue;
        seen.append(h.offset);
        const QString t = text(h);
        if (!t.trimmed().isEmpty()) out.append(t);
    }
    return out;
}

QString Dictd::shortName()
{
    for (const char *k : {"\x01" "00-database-short", "\x01" "00databaseshort"}) {
        auto it = lowerBound(k);
        if (it == m_entries.end() || it->key != k) continue;
        QString t = text(hitAt(*it)).trimmed();
        // "00-database-short\n     Name" or just the name
        const QStringList lines = t.split(u'\n', Qt::SkipEmptyParts);
        for (const QString &l : lines) {
            const QString s = l.trimmed();
            if (!s.isEmpty() && !s.startsWith(QLatin1String("00-database")) && !s.startsWith(QLatin1String("00database"))) return s;
        }
    }
    return QFileInfo(m_base).fileName();
}

}   // namespace dict
