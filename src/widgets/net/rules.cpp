#include "rules.h"

#include <QRegularExpression>
#include <QSet>
#include <QUrlQuery>

#include <algorithm>
#include <cstring>

namespace zirah::widgetnet
{
namespace
{
const QByteArray kDots = QByteArray("\xE2\x80\xA2\xE2\x80\xA2\xE2\x80\xA2");   // •••

bool isToken(const QByteArray &name)
{
    if (name.isEmpty() || name.size() > 64) return false;
    for (const char c : name) {
        const bool ok = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9')
                        || QByteArrayView("!#$%&'*+-.^_`|~").contains(c);
        if (!ok) return false;
    }
    return true;
}

// The headers Zirah keeps for itself, in lower case
bool zirahsHeader(const QByteArray &lower)
{
    static const QList<QByteArray> exact{"authorization", "proxy-authorization", "cookie", "cookie2", "host", "connection",
                                         "content-length", "transfer-encoding", "te", "trailer", "upgrade", "keep-alive",
                                         "expect", "via", "forwarded", "user-agent", "accept-encoding", "origin", "referer",
                                         // a reply in pieces, or in another encoding, could carry a key past the masking
                                         "range", "if-range", "accept-charset",
                                         // another method than the one the courier was asked for
                                         "x-http-method-override", "x-http-method", "x-method-override"};
    if (exact.contains(lower)) return true;
    for (const char *prefix : {"proxy-", "sec-", "x-forwarded-"})
        if (lower.startsWith(prefix)) return true;
    return false;
}
}

bool isHostName(const QString &name)
{
    static const QRegularExpression re(QStringLiteral("^(?=.{4,253}$)([a-z0-9]([a-z0-9-]{0,61}[a-z0-9])?\\.)+[a-z]([a-z0-9-]{0,61}[a-z0-9])?$"));
    return re.match(name).hasMatch();
}

bool isKeyHost(const QString &name)
{
    if (!isHostName(name)) return false;
    for (const QString &label : name.split(u'.'))
        if (label.startsWith(QLatin1String("xn--"))) return false;
    return true;
}

QString KeySpec::howWord() const
{
    switch (how) {
    case Bearer: return QStringLiteral("bearer");
    case Query: return QStringLiteral("query");
    case Header: return QStringLiteral("header");
    }
    return {};
}

QString KeySpec::text() const
{
    QString s = host + u' ' + (how == Bearer ? QStringLiteral("Bearer") : how == Query ? u'?' + name : name);
    if (!link.isEmpty()) s += u' ' + link;
    return s;
}

bool howFromWord(const QString &word, KeySpec::How *how)
{
    if (word == u"bearer") *how = KeySpec::Bearer;
    else if (word == u"query") *how = KeySpec::Query;
    else if (word == u"header") *how = KeySpec::Header;
    else return false;
    return true;
}

bool parseKey(const QString &spec, const QStringList &online, KeySpec *out)
{
    const QStringList parts = spec.simplified().split(u' ', Qt::SkipEmptyParts);
    if (parts.size() < 2 || parts.size() > 3) return false;
    KeySpec k;
    k.host = parts.at(0).toLower();
    if (!isKeyHost(k.host) || !online.contains(k.host)) return false;
    const QString how = parts.at(1);
    static const QRegularExpression param(QStringLiteral("^[A-Za-z0-9_.-]{1,40}$"));
    static const QRegularExpression header(QStringLiteral("^[A-Za-z0-9-]{1,40}$"));
    if (how.compare(QLatin1String("Bearer"), Qt::CaseInsensitive) == 0) {
        k.how = KeySpec::Bearer;
    } else if (how.startsWith(u'?')) {
        k.how = KeySpec::Query;
        k.name = how.mid(1);
        if (!param.match(k.name).hasMatch()) return false;
    } else {
        k.how = KeySpec::Header;
        k.name = how;
        if (!header.match(k.name).hasMatch()) return false;
        const QByteArray lower = k.name.toLatin1().toLower();
        // (Authorization itself may carry a key as it is: some sites want "Authorization: KEY")
        if (lower != "authorization" && zirahsHeader(lower)) return false;
    }
    if (parts.size() == 3) {
        // Only a page on the key's own site: on its host or a domain it's under
        const QUrl u(parts.at(2), QUrl::StrictMode);
        const QString h = u.host(QUrl::EncodeUnicode).toLower();
        if (u.isValid() && u.scheme() == u"https" && u.userInfo().isEmpty() && (u.port() == -1 || u.port() == 443) && isKeyHost(h)
            && (h == k.host || k.host.endsWith(u'.' + h)))
            k.link = u.toString(QUrl::FullyEncoded);
    }
    *out = k;
    return true;
}

QList<KeySpec> parseKeys(const QStringList &specs, const QStringList &online)
{
    QList<KeySpec> out;
    for (const QString &s : specs) {
        KeySpec k;
        if (!parseKey(s, online, &k)) continue;
        if (std::any_of(out.begin(), out.end(), [&k](const KeySpec &o) { return o.host == k.host; })) continue;
        if (out.size() >= MaxKeys) break;
        out << k;
    }
    return out;
}

QStringList keyTexts(const QList<KeySpec> &keys)
{
    QStringList out;
    for (const KeySpec &k : keys) out << k.text();
    return out;
}

QByteArray cleanKey(const QString &pasted)
{
    const QByteArray k = pasted.trimmed().toUtf8();
    return isKey(k) ? k : QByteArray();
}

bool isKey(const QByteArray &key)
{
    if (key.size() < 8 || key.size() > 4096) return false;
    for (const char c : key)
        if (c < 0x21 || c > 0x7E) return false;
    return true;
}

QString endingOf(const QByteArray &key)
{
    return key.size() >= 16 ? QString::fromLatin1(key.right(4)) : QString();
}

bool urlAllowed(const QUrl &url, const QStringList &online)
{
    if (!url.isValid() || url.scheme() != u"https" || !url.userInfo().isEmpty()) return false;
    if (url.port() != -1 && url.port() != 443) return false;
    const QString host = url.host(QUrl::EncodeUnicode);
    // Exactly as agreed: lower case already (QUrl lowers it), no trailing dot
    return isHostName(host) && online.contains(host);
}

bool methodAllowed(const QByteArray &method) { return method == "GET" || method == "HEAD" || method == "POST"; }

bool headerAllowed(const QByteArray &name, const QByteArray &keyHeader)
{
    if (!isToken(name)) return false;
    const QByteArray lower = name.toLower();
    return !zirahsHeader(lower) && (keyHeader.isEmpty() || lower != keyHeader);
}

bool headerValueAllowed(const QByteArray &value)
{
    if (value.size() > 1024) return false;
    for (const char c : value)
        if (c == '\r' || c == '\n' || c == '\0') return false;
    return true;
}

QList<Header> cleanHeaders(const QList<Header> &asked, const QByteArray &keyHeader)
{
    QList<Header> out;
    for (const Header &h : asked) {
        if (out.size() >= 16) break;
        if (headerAllowed(h.first, keyHeader) && headerValueAllowed(h.second)) out << h;
    }
    return out;
}

bool replyHeaderKept(const QByteArray &name)
{
    static const QList<QByteArray> kept{"content-type", "content-language", "cache-control", "expires", "etag", "last-modified", "date",
                                        "retry-after", "x-ratelimit-limit", "x-ratelimit-remaining", "x-ratelimit-reset"};
    return kept.contains(name.toLower());
}

QUrl withKeyInQuery(const QUrl &url, const QString &name, const QByteArray &key)
{
    QUrl u(url);
    QUrlQuery q(u);
    q.removeAllQueryItems(name);
    // Percent-encoded as a value: anything but unreserved characters
    q.addQueryItem(name, QString::fromLatin1(QUrl::toPercentEncoding(QString::fromLatin1(key))));
    u.setQuery(q.query(QUrl::FullyEncoded), QUrl::StrictMode);
    return u;
}

Header keyHeader(const KeySpec &spec, const QByteArray &key)
{
    if (spec.how == KeySpec::Bearer) return {QByteArrayLiteral("Authorization"), QByteArrayLiteral("Bearer ") + key};
    return {spec.name.toLatin1(), key};
}

namespace
{
// The part of base64(`lead` zero bytes + key) that comes from the key alone:
// how the key reads inside a base64 text at any of the three alignments
QByteArray base64Middle(const QByteArray &key, int lead, QByteArray::Base64Options how)
{
    const QByteArray enc = (QByteArray(lead, '\0') + key).toBase64(how | QByteArray::OmitTrailingEquals);
    const qsizetype skip = lead == 0 ? 0 : lead == 1 ? 2 : 3;
    const qsizetype total = lead + key.size();
    // the last characters share bits with whatever follows the key
    const qsizetype keep = (total / 3) * 4 - skip;
    return keep > 0 ? enc.mid(skip, keep) : QByteArray();
}

quint64 window(const char *p)
{
    quint64 w;
    std::memcpy(&w, p, sizeof w);
    return w;
}

QByteArray lowered(const QByteArray &b)
{
    QByteArray out = b;
    for (char &c : out)
        if (c >= 'A' && c <= 'Z') c = char(c - 'A' + 'a');
    return out;
}

constexpr qsizetype kRun = 8;   // this many bytes of a key in a row are masked wherever they stand
}

QList<QByteArray> keyForms(const QByteArray &key)
{
    QList<QByteArray> forms{key};
    auto add = [&forms](const QByteArray &f) {
        if (!f.isEmpty() && !forms.contains(f)) forms << f;
    };
    const QByteArray upper = QUrl::toPercentEncoding(QString::fromLatin1(key));
    add(upper);
    // The same with lower-case hex digits
    QByteArray lower = upper;
    for (qsizetype i = 0; i + 2 < lower.size(); ++i)
        if (lower.at(i) == '%') {
            lower[i + 1] = char(QChar::toLower(uint(uchar(lower.at(i + 1)))));
            lower[i + 2] = char(QChar::toLower(uint(uchar(lower.at(i + 2)))));
        }
    add(lower);
    // As a JSON string writes it
    QByteArray json = key;
    json.replace('\\', "\\\\").replace('"', "\\\"").replace('/', "\\/");
    add(json);
    QByteArray jsonPlain = key;
    jsonPlain.replace('\\', "\\\\").replace('"', "\\\"");
    add(jsonPlain);
    // Every sign but letters and digits as \u00XX (as Go and others write JSON), and as HTML writes it
    QByteArray uEscaped, html;
    for (const char c : key) {
        const bool plain = (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
        uEscaped += plain ? QByteArray(1, c) : QByteArray("\\u00") + QByteArray::number(uchar(c), 16).rightJustified(2, '0');
        html += c == '&' ? QByteArray("&amp;") : c == '<' ? QByteArray("&lt;") : c == '>' ? QByteArray("&gt;")
              : c == '"' ? QByteArray("&quot;") : c == '\'' ? QByteArray("&#39;") : QByteArray(1, c);
    }
    add(uEscaped);
    add(html);
    // Inside base64, plain and for addresses, at the three alignments
    for (int lead = 0; lead < 3; ++lead) {
        add(base64Middle(key, lead, QByteArray::Base64Encoding));
        add(base64Middle(key, lead, QByteArray::Base64UrlEncoding));
    }
    // Longest first, so a longer form is masked before a part of it
    std::sort(forms.begin(), forms.end(), [](const QByteArray &a, const QByteArray &b) { return a.size() > b.size(); });
    return forms;
}

Masker::Masker(const QList<QByteArray> &forms)
{
    for (const QByteArray &f : forms)
        if (!f.isEmpty() && !m_forms.contains(f)) m_forms << f;
    std::sort(m_forms.begin(), m_forms.end(), [](const QByteArray &a, const QByteArray &b) { return a.size() > b.size(); });
    for (const QByteArray &f : std::as_const(m_forms)) {
        const QByteArray l = lowered(f);
        for (qsizetype i = 0; i + kRun <= l.size(); ++i) m_runs.insert(window(l.constData() + i));
    }
}

void Masker::clear()
{
    for (QByteArray &f : m_forms) {
        f.detach();
        std::memset(f.data(), 0, size_t(f.size()));
    }
    m_forms.clear();
    m_runs.clear();
}

QByteArray Masker::operator()(QByteArray data) const
{
    // A whole form, then any run of kRun bytes of one, in any case
    for (const QByteArray &f : m_forms) data.replace(f, kDots);
    if (m_runs.isEmpty() || data.size() < kRun) return data;
    const QByteArray l = lowered(data);
    QByteArray out;
    qsizetype copied = 0, coverEnd = -1, coverStart = -1;
    auto flush = [&] {
        if (coverStart < 0) return;
        out += data.mid(copied, coverStart - copied);
        out += kDots;
        copied = coverEnd;
        coverStart = coverEnd = -1;
    };
    for (qsizetype i = 0; i + kRun <= l.size(); ++i) {
        if (!m_runs.contains(window(l.constData() + i))) continue;
        if (coverStart >= 0 && i <= coverEnd) {
            coverEnd = i + kRun;
        } else {
            flush();
            coverStart = i;
            coverEnd = i + kRun;
        }
    }
    flush();
    if (copied == 0) return data;
    out += data.mid(copied);
    return out;
}

bool Masker::found(const QByteArray &data) const
{
    return (*this)(data) != data;
}

QByteArray masked(const QByteArray &data, const QList<QByteArray> &forms)
{
    return Masker(forms)(data);
}

bool containsKey(const QByteArray &data, const QList<QByteArray> &forms)
{
    return Masker(forms).found(data);
}

QUrl redirectTarget(const QUrl &from, const QByteArray &location)
{
    if (location.isEmpty() || location.size() > 8192) return {};
    const QUrl rel = QUrl::fromEncoded(location, QUrl::StrictMode);
    if (!rel.isValid()) return {};
    return from.resolved(rel);
}
}
