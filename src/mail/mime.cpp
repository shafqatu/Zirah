#include "mime.h"

#include <vmime/vmime.hpp>
#include <vmime/contentDispositionField.hpp>
#include <vmime/contentTypeField.hpp>

#include <QLocale>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QStringDecoder>
#include <QTextBlock>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextFragment>
#include <QTimeZone>
#include <QUrl>
#include <QUuid>

namespace mail::mime
{
namespace
{
// A QTextDocument that never loads anything: used to read and clean HTML.
class InertDocument : public QTextDocument
{
  protected:
    QVariant loadResource(int, const QUrl &) override { return {}; }
};

// The text without its <name …>…</name> blocks (any case), as the expression
// <(names)\b[^>]*>.*?</\1\s*> takes them out, but in one pass: that expression
// read the rest of the message again for every opening tag that has no
// closing one, so mail of nothing but "<style>" kept the reader busy for hours.
// What isn't found once (a '>', a closing tag) isn't looked for again.
QString withoutBlocks(const QString &s, const QStringList &names)
{
    auto wordChar = [](QChar c) { return c.isLetterOrNumber() || c == u'_'; };
    QString out;
    out.reserve(s.size());
    QList<bool> unclosed(names.size(), false);   // no "</name>" after where it was last looked for
    qsizetype gt = -1;                           // the next '>' (-2: there's none further on)
    qsizetype kept = 0, at = 0;
    while ((at = s.indexOf(u'<', at)) >= 0) {
        qsizetype end = -1;
        for (qsizetype n = 0; n < names.size() && end < 0 && gt != -2; ++n) {
            const QString &name = names.at(n);
            const qsizetype after = at + 1 + name.size();
            if (unclosed.at(n) || after >= s.size() || wordChar(s.at(after))
                || QStringView(s).mid(at + 1, name.size()).compare(QStringView(name), Qt::CaseInsensitive) != 0)
                continue;
            if (gt < after) gt = s.indexOf(u'>', after);
            if (gt < 0) { gt = -2; break; }
            const QString close = QStringLiteral("</") + name;
            for (qsizetype c = gt + 1; (c = s.indexOf(close, c, Qt::CaseInsensitive)) >= 0; c += close.size()) {
                qsizetype e = c + close.size();
                while (e < s.size() && s.at(e).isSpace()) ++e;
                if (e < s.size() && s.at(e) == u'>') { end = e + 1; break; }
            }
            if (end < 0) unclosed[n] = true;
        }
        if (end < 0) { ++at; continue; }
        out += QStringView(s).mid(kept, at - kept);
        kept = at = end;
    }
    out += QStringView(s).mid(kept);
    return out;
}

// Bytes that aren't UTF-8 are read as Windows-1252, as browsers do with "Latin-1".
QString fromWindows1252(const std::string &raw)
{
    try {
        std::string out;
        vmime::charset::convert(raw, out, vmime::charset("windows-1252"), vmime::charsets::UTF_8);
        return QString::fromUtf8(out);
    } catch (const std::exception &) {
        return QString::fromLatin1(QByteArray::fromStdString(raw));
    }
}

QString fromBytes(const QByteArray &b)
{
    QStringDecoder utf8(QStringDecoder::Utf8, QStringDecoder::Flag::Stateless);
    const QString s = utf8(b);
    return utf8.hasError() ? fromWindows1252(b.toStdString()) : s;
}

QString toUnicode(const std::string &raw, QString charset)
{
    charset = charset.trimmed().toLower();
    const QByteArray bytes = QByteArray::fromStdString(raw);
    // Mail labelled Latin-1 is nearly always Windows-1252 (curly quotes, dashes)
    if (charset == "iso-8859-1" || charset == "latin1" || charset == "iso_8859-1" || charset == "l1" || charset == "cp819")
        return fromWindows1252(raw);
    if (charset.isEmpty() || charset == "utf-8" || charset == "utf8" || charset == "us-ascii" || charset == "ascii")
        return fromBytes(bytes);
    try {
        std::string out;
        vmime::charset::convert(raw, out, vmime::charset(charset.toStdString()), vmime::charsets::UTF_8);
        return QString::fromUtf8(out);
    } catch (const std::exception &) {
        return fromBytes(bytes);
    }
}

QString wordText(const vmime::word &w)
{
    const std::string &buf = w.getBuffer();
    const QString cs = QString::fromStdString(w.getCharset().getName()).toLower();
    bool high = false;
    for (char c : buf) if (static_cast<unsigned char>(c) >= 0x80) { high = true; break; }
    // Raw UTF-8 in headers (common, and allowed by RFC 6532) isn't really "us-ascii"
    if (high && (cs.isEmpty() || cs == "us-ascii")) return fromBytes(QByteArray::fromStdString(buf));
    return toUnicode(buf, cs);
}

QString textOf(const vmime::text &t)
{
    QString out;
    for (size_t i = 0; i < t.getWordCount(); ++i) out += wordText(*t.getWordAt(i));
    return out;
}

Address addressOf(const vmime::mailbox &mb)
{
    Address a;
    a.name = textOf(mb.getName()).trimmed();
    a.email = QString::fromStdString(mb.getEmail().toString()).trimmed();
    if (a.name.size() > 1 && a.name.startsWith('"') && a.name.endsWith('"')) a.name = a.name.mid(1, a.name.size() - 2);
    if (a.name.compare(a.email, Qt::CaseInsensitive) == 0) a.name.clear();
    return a;
}

QList<Address> addressesOf(const vmime::shared_ptr<const vmime::headerFieldValue> &value)
{
    QList<Address> out;
    if (auto list = vmime::dynamicCast<const vmime::addressList>(value)) {
        for (size_t i = 0; i < list->getAddressCount(); ++i) {
            auto addr = list->getAddressAt(i);
            if (addr->isGroup()) {
                auto group = vmime::dynamicCast<const vmime::mailboxGroup>(addr);
                for (size_t j = 0; group && j < group->getMailboxCount(); ++j) out << addressOf(*group->getMailboxAt(j));
            } else if (auto mb = vmime::dynamicCast<const vmime::mailbox>(addr)) {
                out << addressOf(*mb);
            }
        }
    } else if (auto mb = vmime::dynamicCast<const vmime::mailbox>(value)) {
        out << addressOf(*mb);
    } else if (auto list = vmime::dynamicCast<const vmime::mailboxList>(value)) {
        for (size_t i = 0; i < list->getMailboxCount(); ++i) out << addressOf(*list->getMailboxAt(i));
    }
    out.removeIf([](const Address &a) { return a.email.isEmpty(); });
    return out;
}

vmime::shared_ptr<vmime::headerField> field(const vmime::header &h, const char *name)
{
    try {
        if (!h.hasField(name)) return nullptr;
        return h.findField(name);
    } catch (const std::exception &) {
        return nullptr;
    }
}

QString fieldText(const vmime::header &h, const char *name)
{
    auto f = field(h, name);
    if (!f || !f->getValue()) return {};
    try {
        return QString::fromStdString(f->getValue()->generate()).simplified();
    } catch (const std::exception &) {
        return {};
    }
}

ContentType contentTypeOfHeader(const vmime::header &h)
{
    ContentType ct;
    ct.type = "text/plain";
    auto f = vmime::dynamicCast<vmime::contentTypeField>(field(h, "Content-Type"));
    if (!f) return ct;
    try {
        if (auto mt = f->getValue<vmime::mediaType>())
            ct.type = QString::fromStdString(mt->getType() + "/" + mt->getSubType()).toLower();
        for (const auto &p : f->getParameterList())
            ct.params.insert(QString::fromStdString(p->getName()).toLower(), wordText(p->getValue()));
    } catch (const std::exception &) {}
    return ct;
}

QString dispositionOf(const vmime::header &h, QString *filename)
{
    auto f = vmime::dynamicCast<vmime::contentDispositionField>(field(h, "Content-Disposition"));
    if (!f) return {};
    QString name;
    try {
        if (auto d = f->getValue<vmime::contentDisposition>()) name = QString::fromStdString(d->getName()).toLower();
        for (const auto &p : f->getParameterList())
            if (QString::fromStdString(p->getName()).toLower() == "filename") *filename = wordText(p->getValue());
    } catch (const std::exception &) {}
    return name;
}

QByteArray decodedData(const vmime::bodyPart &part)
{
    std::string raw;
    try {
        vmime::utility::outputStreamStringAdapter os(raw);
        part.getBody()->getContents()->extract(os);
    } catch (const std::exception &) {}
    return QByteArray::fromStdString(raw);
}

QString extensionFor(const QString &type)
{
    static const QHash<QString, QString> ext{{"image/png", ".png"}, {"image/jpeg", ".jpg"}, {"image/gif", ".gif"},
                                             {"application/pdf", ".pdf"}, {"text/calendar", ".ics"}, {"text/plain", ".txt"},
                                             {"text/html", ".html"}, {"message/rfc822", ".eml"}};
    return ext.value(type);
}

void walk(const vmime::bodyPart &part, Body &b, int depth, bool alternative)
{
    if (depth > 24) return;
    const vmime::header &h = *part.getHeader();
    const ContentType ct = contentTypeOfHeader(h);
    auto body = part.getBody();
    if (ct.type.startsWith("multipart/")) {
        const size_t n = body->getPartCount();
        if (ct.type == "multipart/signed" || ct.type == "multipart/encrypted") {
            if (n) walk(*body->getPartAt(0), b, depth + 1, alternative);
            return;
        }
        if (ct.type == "multipart/related") {
            // The root is the "start" part, or the first
            size_t root = 0;
            const QString start = ct.params.value("start").remove('<').remove('>').trimmed();
            for (size_t i = 0; !start.isEmpty() && i < n; ++i)
                if (fieldText(*body->getPartAt(i)->getHeader(), "Content-ID").remove('<').remove('>') == start) root = i;
            for (size_t i = 0; i < n; ++i)
                walk(*body->getPartAt(i), b, depth + 1, i == root ? alternative : false);
            return;
        }
        for (size_t i = 0; i < n; ++i) walk(*body->getPartAt(i), b, depth + 1, ct.type == "multipart/alternative");
        return;
    }
    if (ct.type == "application/pkcs7-signature" || ct.type == "application/x-pkcs7-signature") return;

    QString filename;
    const QString disposition = dispositionOf(h, &filename);
    if (filename.isEmpty()) filename = ct.params.value("name");
    const bool text = ct.type == "text/plain" || ct.type == "text/html";
    if (text && disposition != "attachment" && (filename.isEmpty() || disposition == "inline")) {
        std::string raw;
        try {
            vmime::utility::outputStreamStringAdapter os(raw);
            body->getContents()->extract(os);
        } catch (const std::exception &) {}
        QString t = toUnicode(raw, ct.params.value("charset"));
        t.replace("\r\n", "\n");
        QString &target = ct.type == "text/plain" ? b.plain : b.html;
        if (target.isEmpty()) target = t;
        else if (!alternative) target += ct.type == "text/plain" ? "\n\n" + t : "<hr>" + t;
        return;
    }
    Part p;
    p.type = ct.type;
    p.name = filename.trimmed();
    p.contentId = fieldText(h, "Content-ID").remove('<').remove('>').trimmed();
    p.data = decodedData(part);
    if (p.name.isEmpty() && ct.type == "message/rfc822") {
        const Envelope inner = envelopeOf(p.data);
        p.name = (inner.subject.isEmpty() ? QObject::tr("Forwarded message") : inner.subject) + ".eml";
    }
    if (p.name.isEmpty()) p.name = QObject::tr("Attachment") + extensionFor(ct.type);
    if (!p.contentId.isEmpty() && ct.type.startsWith("image/") && disposition != "attachment") b.related << p;
    else b.attachments << p;
}

QByteArray hexByte(uchar c)
{
    static const char digits[] = "0123456789ABCDEF";
    return QByteArray("=") + digits[c >> 4] + digits[c & 15];
}

bool isAscii(const QString &s)
{
    for (QChar c : s) if (c.unicode() > 126 || (c.unicode() < 32 && c != '\t')) return false;
    return true;
}

// RFC 2047 words for UTF-8 text, each at most 75 characters long.
QList<QByteArray> encodedWords(const QString &text, int used = 0)
{
    QList<QByteArray> words;
    QByteArray chunk;
    // The first word shares its line with the field name
    int limit = qBound(3, 3 * ((64 - used) / 4), 45);
    for (int i = 0; i < text.size(); ++i) {
        // Keep surrogate pairs together
        const int len = (text.at(i).isHighSurrogate() && i + 1 < text.size()) ? 2 : 1;
        const QByteArray ch = text.mid(i, len).toUtf8();
        i += len - 1;
        if (chunk.size() + ch.size() > limit && !chunk.isEmpty()) {
            words << "=?utf-8?B?" + chunk.toBase64() + "?=";
            chunk.clear();
            limit = 45;
        }
        chunk += ch;
    }
    if (!chunk.isEmpty() || words.isEmpty()) words << "=?utf-8?B?" + chunk.toBase64() + "?=";
    return words;
}

QByteArray aceEmail(const QString &email)
{
    const int at = email.lastIndexOf('@');
    if (at < 0) return email.toUtf8();
    const QByteArray domain = QUrl::toAce(email.mid(at + 1));
    return email.left(at).toUtf8() + "@" + (domain.isEmpty() ? email.mid(at + 1).toUtf8() : domain);
}

QByteArray paramValue(const char *name, const QString &value, bool rfc2231)
{
    if (isAscii(value)) {
        QString v = value;
        v.replace('\\', "\\\\").replace('"', "\\\"");
        return QByteArray(name) + "=\"" + v.toLatin1() + "\"";
    }
    if (!rfc2231) return QByteArray(name) + "=\"" + encodedWords(value).join(" ") + "\"";
    return QByteArray(name) + "*=utf-8''" + value.toUtf8().toPercentEncoding();
}
}

// ---- reading ------------------------------------------------------------------

QString Address::full() const
{
    if (name.isEmpty()) return email;
    return name + " <" + email + ">";
}

QByteArray headerBlock(const QByteArray &entity)
{
    const int crlf = entity.indexOf("\r\n\r\n");
    const int lf = entity.indexOf("\n\n");
    int end = -1;
    if (crlf >= 0 && (lf < 0 || crlf <= lf)) end = crlf + 2;
    else if (lf >= 0) end = lf + 1;
    if (entity.startsWith("\r\n") || entity.startsWith("\n")) return {};
    return end < 0 ? entity : entity.left(end);
}

QString rawHeader(const QByteArray &entity, const QByteArray &name)
{
    const QList<QByteArray> lines = headerBlock(entity).split('\n');
    QByteArray value;
    bool inside = false;
    for (QByteArray line : lines) {
        if (line.endsWith('\r')) line.chop(1);
        if (inside && (line.startsWith(' ') || line.startsWith('\t'))) { value += ' ' + line.trimmed(); continue; }
        if (inside) break;
        const int colon = line.indexOf(':');
        if (colon > 0 && line.left(colon).trimmed().compare(name, Qt::CaseInsensitive) == 0) {
            inside = true;
            value = line.mid(colon + 1).trimmed();
        }
    }
    return QString::fromUtf8(value);
}

ContentType parseContentType(const QString &value)
{
    ContentType ct;
    // Split on ';' outside quotes
    QStringList parts;
    QString cur;
    bool quoted = false;
    for (int i = 0; i < value.size(); ++i) {
        const QChar c = value.at(i);
        if (c == '\\' && quoted && i + 1 < value.size()) { cur += value.at(++i); continue; }
        if (c == '"') { quoted = !quoted; cur += c; continue; }
        if (c == ';' && !quoted) { parts << cur; cur.clear(); continue; }
        cur += c;
    }
    parts << cur;
    ct.type = parts.value(0).trimmed().toLower();
    if (ct.type.isEmpty()) ct.type = "text/plain";
    QMap<QString, QMap<int, QString>> continued;
    for (int i = 1; i < parts.size(); ++i) {
        const int eq = parts[i].indexOf('=');
        if (eq <= 0) continue;
        QString key = parts[i].left(eq).trimmed().toLower();
        QString val = parts[i].mid(eq + 1).trimmed();
        if (val.size() >= 2 && val.startsWith('"') && val.endsWith('"')) val = val.mid(1, val.size() - 2);
        // RFC 2231: name*=charset'lang'%XX, name*0=…, name*1*=…
        static const QRegularExpression section(R"(^(.+)\*(\d+)\*?$)");
        if (const auto m = section.match(key); m.hasMatch()) {
            continued[m.captured(1)][m.captured(2).toInt()] = val;
            continue;
        }
        if (key.endsWith('*')) {
            key.chop(1);
            const int q = val.indexOf('\'');
            const int q2 = q >= 0 ? val.indexOf('\'', q + 1) : -1;
            val = q2 > 0 ? QString::fromUtf8(QByteArray::fromPercentEncoding(val.mid(q2 + 1).toLatin1())) : val;
        }
        ct.params.insert(key, val);
    }
    for (auto it = continued.cbegin(); it != continued.cend(); ++it) {
        QString joined;
        for (const QString &v : it.value()) joined += v;
        const int q = joined.indexOf('\'');
        const int q2 = q >= 0 ? joined.indexOf('\'', q + 1) : -1;
        if (q2 > 0) joined = QString::fromUtf8(QByteArray::fromPercentEncoding(joined.mid(q2 + 1).toLatin1()));
        ct.params.insert(it.key(), joined);
    }
    return ct;
}

ContentType contentTypeOf(const QByteArray &entity)
{
    const QString v = rawHeader(entity, "Content-Type");
    if (v.isEmpty()) return ContentType{"text/plain", {}};
    return parseContentType(v);
}

Envelope envelopeOf(const vmime::header &h)
{
    Envelope e;
    if (auto f = field(h, "Subject")) {
        if (auto t = f->getValue<vmime::text>()) e.subject = textOf(*t).simplified();
    }
    if (auto f = field(h, "From")) e.from = addressesOf(f->getValue()).value(0);
    if (auto f = field(h, "To")) e.to = addressesOf(f->getValue());
    if (auto f = field(h, "Cc")) e.cc = addressesOf(f->getValue());
    if (auto f = field(h, "Reply-To")) e.replyTo = addressesOf(f->getValue());
    if (auto f = field(h, "Date")) {
        if (auto d = f->getValue<vmime::datetime>()) {
            const QDate day(d->getYear(), d->getMonth(), d->getDay());
            if (day.isValid() && d->getYear() > 1971)
                e.date = QDateTime(day, QTime(d->getHour(), d->getMinute(), d->getSecond()),
                                   QTimeZone::fromSecondsAheadOfUtc(d->getZone() * 60));
        }
    }
    e.messageId = fieldText(h, "Message-Id");
    e.inReplyTo = fieldText(h, "In-Reply-To");
    e.references = fieldText(h, "References");
    e.contentType = contentTypeOfHeader(h);
    return e;
}

Envelope envelopeOf(const QByteArray &message)
{
    try {
        vmime::header h;
        h.parse(headerBlock(message).toStdString());
        return envelopeOf(h);
    } catch (const std::exception &) {
        return {};
    }
}

Body parseBody(const QByteArray &entity)
{
    Body b;
    // vmime reads each multipart inside another by recursion, as deep as the
    // mail goes; walk() stops at 24 levels, but only after vmime has read them
    // all. A message with more parts-in-parts than any mail program makes
    // (thousands in a few hundred KB) is shown as its plain text instead.
    {
        const QByteArray lower = entity.toLower();
        if (lower.count("multipart/") + lower.count("message/rfc822") > 200) {
            b.plain = QString::fromUtf8(entity);
            return b;
        }
    }
    try {
        vmime::message msg;
        msg.parse(entity.toStdString());
        walk(msg, b, 0, false);
    } catch (const std::exception &) {
        b.plain = QString::fromUtf8(entity);
    }
    return b;
}

QString htmlToPlain(const QString &html)
{
    static const QStringList blocks{"script", "style", "head", "title"};
    const QString s = withoutBlocks(html.left(2 * 1024 * 1024), blocks);
    InertDocument doc;
    doc.setHtml(s);
    return doc.toPlainText();
}

QString snippetOf(const Body &body, int length)
{
    const QString text = body.plain.isEmpty() ? htmlToPlain(body.html) : body.plain;
    QStringList kept;
    int total = 0;
    for (QString line : text.split('\n')) {
        line = line.trimmed();
        if (line.isEmpty() || line.startsWith('>')) continue;
        kept << line;
        total += line.size();
        if (total > length) break;
    }
    QString s = kept.join(' ').simplified();
    s.remove(QChar(0x200C)).remove(QChar(0x200B)).remove(QChar(0x034F)).remove(QChar(0xFEFF));
    return s.size() > length ? s.left(length - 1).trimmed() + "…" : s;
}

Protection protectionOf(const Body &body)
{
    Protection p;
    static const QRegularExpression links(R"((https://[^\s"'<>]+))", QRegularExpression::CaseInsensitiveOption);
    auto microsoftHost = [](const QUrl &u) {
        const QString h = u.host().toLower();
        for (const char *d : {"office365.com", "outlook.com", "office.com", "microsoft.com", "aka.ms", "protection.outlook.com"})
            if (h == d || h.endsWith(QString(".") + d)) return true;
        return false;
    };
    QString html = body.html;
    bool rpmsg = false, wrapperFile = false;
    for (const Part &a : body.attachments) {
        if (a.name.compare("message.rpmsg", Qt::CaseInsensitive) == 0 || a.type == "application/x-microsoft-rpmsg-message") rpmsg = true;
        if (a.name.compare("message.html", Qt::CaseInsensitive) == 0) {
            wrapperFile = true;
            html += QString::fromUtf8(a.data.left(512 * 1024));
        }
    }
    const QString haystack = html + "\n" + body.plain;
    const bool omeText = haystack.contains("Encryption/retrieve.ashx", Qt::CaseInsensitive)
                         || haystack.contains("office365.com/Encryption", Qt::CaseInsensitive);
    if (!rpmsg && !omeText && !wrapperFile) return p;
    if (!rpmsg && !omeText && wrapperFile && !haystack.contains("encrypt", Qt::CaseInsensitive)) return p;
    p.kind = rpmsg ? "rpmsg" : "ome";
    // The read link: Microsoft's encryption portal first, then any Microsoft link
    QString firstAny;
    for (auto it = links.globalMatch(haystack); it.hasNext();) {
        QString href = it.next().captured(1);
        href.replace("&amp;", "&");
        const QUrl u(href);
        if (!u.isValid()) continue;
        if (firstAny.isEmpty()) firstAny = href;
        if (microsoftHost(u) && href.contains("encryption", Qt::CaseInsensitive)) {
            p.link = href;
            p.linkIsMicrosoft = true;
            return p;
        }
    }
    if (rpmsg) {   // rights-protected mail opens in Outlook on the web
        p.link = "https://outlook.office.com/mail/";
        p.linkIsMicrosoft = true;
        return p;
    }
    p.link = firstAny;
    p.linkIsMicrosoft = !firstAny.isEmpty() && microsoftHost(QUrl(firstAny));
    return p;
}

Html sanitizeHtml(const QString &input, bool allowRemote, const std::function<QString(const QString &)> &inlineUrl)
{
    Html out;
    QString s = input.left(4 * 1024 * 1024);
    // Elements whose content must go too
    static const QStringList dropBlocks{"script", "iframe", "frame", "frameset", "object", "embed", "applet", "noscript", "template",
                                        "svg", "math", "select", "textarea", "button", "audio", "video", "canvas"};
    s = withoutBlocks(s, dropBlocks);
    // Tags that go, keeping what's between them. Only up to the last '>': past
    // it no tag can end, and each opening there sent the expression to the end
    // of the text again (slow on a message of nothing but "<form ")
    static const QRegularExpression dropTags(
        R"(</?(script|iframe|frame|frameset|object|embed|applet|form|input|link|meta|base|param|source|track|picture|isindex|keygen)\b[^>]*>)",
        QRegularExpression::CaseInsensitiveOption);
    {
        const qsizetype lastGt = s.lastIndexOf(u'>');
        s = s.left(lastGt + 1).remove(dropTags) + s.mid(lastGt + 1);
    }
    // Style that would load things: @import and url(...), and background="..."
    static const QRegularExpression imports(R"(@import[^;]*;?)", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression urls(R"(url\s*\()", QRegularExpression::CaseInsensitiveOption);
    static const QRegularExpression background(R"((\s)background\s*=\s*("[^"]*"|'[^']*'|[^\s>]+))", QRegularExpression::CaseInsensitiveOption);
    s.remove(imports);
    s.replace(urls, "x-blocked(");
    s.replace(background, "\\1");

    InertDocument doc;
    doc.setHtml(s);
    struct Edit { int pos, len; bool remove; QTextCharFormat format; };
    QList<Edit> edits;
    for (QTextBlock block = doc.begin(); block.isValid(); block = block.next()) {
        for (auto it = block.begin(); !it.atEnd(); ++it) {
            const QTextFragment frag = it.fragment();
            if (!frag.isValid()) continue;
            QTextCharFormat cf = frag.charFormat();
            bool changed = false;
            if (cf.isImageFormat()) {
                QTextImageFormat img = cf.toImageFormat();
                const QString src = img.name().trimmed();
                const QString lower = src.toLower();
                QString to;
                if (lower.startsWith("cid:") || lower.startsWith("data:image/")) {
                    to = inlineUrl ? inlineUrl(src) : QString();
                } else if (lower.startsWith("http://") || lower.startsWith("https://") || lower.startsWith("//")) {
                    if (allowRemote) to = lower.startsWith("//") ? "https:" + src : src;
                    else ++out.blocked;
                }
                if (to.isEmpty()) {
                    edits << Edit{frag.position(), frag.length(), true, {}};
                    continue;
                }
                if (to != src) {
                    img.setName(to);
                    cf = img;
                    changed = true;
                }
            }
            if (cf.isAnchor() && !cf.anchorHref().isEmpty()) {
                const QString href = cf.anchorHref().trimmed().toLower();
                if (!href.startsWith("http://") && !href.startsWith("https://") && !href.startsWith("mailto:")) {
                    // Not a link any more, and it shouldn't look like one
                    cf.setAnchor(false);
                    cf.setAnchorHref(QString());
                    cf.setFontUnderline(false);
                }
                // Links take the reader's link colour
                cf.clearForeground();
                changed = true;
            }
            if (changed) edits << Edit{frag.position(), frag.length(), false, cf};
        }
    }
    QTextCursor cursor(&doc);
    for (int i = int(edits.size()) - 1; i >= 0; --i) {
        cursor.setPosition(edits[i].pos);
        cursor.setPosition(edits[i].pos + edits[i].len, QTextCursor::KeepAnchor);
        if (edits[i].remove) cursor.removeSelectedText();
        else cursor.setCharFormat(edits[i].format);
    }
    out.html = doc.toHtml();
    return out;
}

QString plainToHtml(const QString &text, const QString &quoteColour)
{
    static const QRegularExpression link(R"((https?://[^\s<>"']+|mailto:[^\s<>"']+))", QRegularExpression::CaseInsensitiveOption);
    QString out;
    out.reserve(text.size() * 1.2);
    for (QString line : text.split('\n')) {
        if (line.endsWith('\r')) line.chop(1);
        QString html;
        int last = 0;
        for (auto it = link.globalMatch(line); it.hasNext();) {
            const auto m = it.next();
            QString url = m.captured(1);
            while (!url.isEmpty() && QString(".,;:!?)]'").contains(url.back())) url.chop(1);
            html += line.mid(last, m.capturedStart(1) - last).toHtmlEscaped();
            html += "<a href=\"" + url.toHtmlEscaped() + "\">" + url.toHtmlEscaped() + "</a>";
            last = m.capturedStart(1) + int(url.size());
        }
        html += line.mid(last).toHtmlEscaped();
        if (html.isEmpty()) html = "&nbsp;";
        const bool quote = line.trimmed().startsWith('>');
        out += "<p style=\"margin:0; white-space: pre-wrap;\">"
               + (quote ? "<span style=\"color:" + quoteColour + "\">" + html + "</span>" : html) + "</p>\n";
    }
    return out;
}

// ---- writing ------------------------------------------------------------------

QByteArray toCrlf(const QByteArray &text)
{
    QByteArray out;
    out.reserve(text.size() + text.size() / 40);
    for (int i = 0; i < text.size(); ++i) {
        const char c = text.at(i);
        if (c == '\r') {
            out += "\r\n";
            if (i + 1 < text.size() && text.at(i + 1) == '\n') ++i;
        } else if (c == '\n') {
            out += "\r\n";
        } else {
            out += c;
        }
    }
    return out;
}

QByteArray newBoundary()
{
    QByteArray rnd(16, 0);
    for (char &c : rnd) c = char(QRandomGenerator::system()->bounded(256));
    return "=_zirah_" + rnd.toHex();
}

QString newMessageId(const QString &fromEmail)
{
    QString domain = fromEmail.mid(fromEmail.lastIndexOf('@') + 1).trimmed();
    if (domain.isEmpty() || !fromEmail.contains('@')) domain = "zirah.invalid";
    return "<" + QUuid::createUuid().toString(QUuid::WithoutBraces) + "@" + QString::fromLatin1(QUrl::toAce(domain)) + ">";
}

QByteArray base64Lines(const QByteArray &data)
{
    const QByteArray b64 = data.toBase64();
    QByteArray out;
    out.reserve(b64.size() + b64.size() / 38 + 4);
    for (int i = 0; i < b64.size(); i += 76) out += b64.mid(i, 76) + "\r\n";
    return out;
}

QByteArray quotedPrintable(const QByteArray &utf8)
{
    QByteArray out;
    QList<QByteArray> lines = utf8.split('\n');
    for (int li = 0; li < lines.size(); ++li) {
        QByteArray line = lines[li];
        if (line.endsWith('\r')) line.chop(1);
        int col = 0;
        for (int i = 0; i < line.size(); ++i) {
            const uchar c = uchar(line.at(i));
            const bool lastOnLine = i == line.size() - 1;
            auto token = [&](int atCol) -> QByteArray {
                if (c == '=' || c > 126 || (c < 32 && c != '\t')) return hexByte(c);
                if ((c == ' ' || c == '\t') && lastOnLine) return hexByte(c);
                // Lines starting "." or "From " are changed by some mail systems
                if (atCol == 0 && (c == '.' || (c == 'F' && line.mid(i, 5) == "From "))) return hexByte(c);
                return QByteArray(1, char(c));
            };
            QByteArray tok = token(col);
            if (col + tok.size() > 75) {
                out += "=\r\n";
                col = 0;
                tok = token(0);
            }
            out += tok;
            col += int(tok.size());
        }
        if (li < lines.size() - 1) out += "\r\n";
    }
    return out;
}

QByteArray encodeHeaderText(const QString &text, int used)
{
    QByteArray out;
    if (isAscii(text) && !text.contains("=?")) {
        int len = used;
        bool first = true;
        for (const QString &w : text.split(' ')) {
            const QByteArray wb = w.toLatin1();
            if (!first) {
                if (len + 1 + wb.size() > 76 && len > 1) { out += "\r\n "; len = 1; }
                else { out += ' '; ++len; }
            }
            out += wb;
            len += int(wb.size());
            first = false;
        }
        return out;
    }
    const QList<QByteArray> words = encodedWords(text, used);
    int len = used;
    for (int i = 0; i < words.size(); ++i) {
        if (i > 0) {
            if (len + 1 + words[i].size() > 76) { out += "\r\n "; len = 1; }
            else { out += ' '; ++len; }
        }
        out += words[i];
        len += int(words[i].size());
    }
    return out;
}

QByteArray encodeAddress(const Address &a)
{
    const QByteArray email = aceEmail(a.email.trimmed());
    if (a.name.trimmed().isEmpty()) return email;
    const QString name = a.name.trimmed();
    QByteArray phrase;
    if (isAscii(name)) {
        static const QRegularExpression specials(R"([()<>\[\]:;@\\,."])");
        if (name.contains(specials)) {
            QString q = name;
            q.replace('\\', "\\\\").replace('"', "\\\"");
            phrase = "\"" + q.toLatin1() + "\"";
        } else {
            phrase = name.toLatin1();
        }
    } else {
        phrase = encodedWords(name).join(' ');
    }
    return phrase + " <" + email + ">";
}

QByteArray encodeAddressList(const QList<Address> &list, int used)
{
    QByteArray out;
    int len = used;
    for (int i = 0; i < list.size(); ++i) {
        const QByteArray a = encodeAddress(list[i]);
        if (i > 0) {
            out += ',';
            ++len;
            if (len + 1 + a.size() > 76) { out += "\r\n "; len = 1; }
            else { out += ' '; ++len; }
        }
        out += a;
        len += int(a.size());
    }
    return out;
}

QByteArray rfc5322Date(const QDateTime &when)
{
    const int offset = when.offsetFromUtc() / 60;
    const QString zone = QString("%1%2%3").arg(offset < 0 ? '-' : '+').arg(qAbs(offset) / 60, 2, 10, QChar('0')).arg(qAbs(offset) % 60, 2, 10, QChar('0'));
    return (QLocale::c().toString(when, "ddd, d MMM yyyy HH:mm:ss ") + zone).toLatin1();
}

QByteArray buildContent(const Outgoing &o)
{
    QByteArray text = "Content-Type: text/plain; charset=utf-8\r\n"
                      "Content-Transfer-Encoding: quoted-printable\r\n\r\n";
    QByteArray body = o.text.toUtf8();
    if (!body.endsWith('\n')) body += '\n';
    text += quotedPrintable(body);
    if (!o.calendar.isEmpty()) {
        // iMIP (RFC 6047): the text and the calendar part as alternatives of one another
        const QByteArray b = newBoundary();
        const QByteArray method = o.calendarMethod.isEmpty() ? QByteArray("REPLY") : o.calendarMethod.toLatin1().toUpper();
        QByteArray out = "Content-Type: multipart/alternative;\r\n boundary=\"" + b + "\"\r\n\r\n";
        out += "--" + b + "\r\n" + text + "\r\n";
        out += "--" + b + "\r\n";
        out += "Content-Type: text/calendar; charset=utf-8; method=" + method + "\r\n";
        out += "Content-Transfer-Encoding: base64\r\n\r\n";
        out += base64Lines(o.calendar);
        out += "--" + b + "--\r\n";
        return out;
    }
    if (o.attachments.isEmpty()) return text;

    const QByteArray boundary = newBoundary();
    QByteArray out = "Content-Type: multipart/mixed;\r\n boundary=\"" + boundary + "\"\r\n\r\n";
    out += "This is a multi-part message in MIME format.\r\n";
    out += "--" + boundary + "\r\n" + text + "\r\n";
    for (const Part &a : o.attachments) {
        const QString type = a.type.isEmpty() ? QStringLiteral("application/octet-stream") : a.type;
        out += "--" + boundary + "\r\n";
        out += "Content-Type: " + type.toLatin1() + ";\r\n " + paramValue("name", a.name, false) + "\r\n";
        out += "Content-Transfer-Encoding: base64\r\n";
        out += "Content-Disposition: attachment;\r\n " + paramValue("filename", a.name, true) + "\r\n\r\n";
        out += base64Lines(a.data);
    }
    out += "--" + boundary + "--\r\n";
    return out;
}

QByteArray buildHeaders(const Outgoing &o, const QString &messageId, const QDateTime &date)
{
    QByteArray h;
    h += "Date: " + rfc5322Date(date) + "\r\n";
    h += "From: " + encodeAddress(o.from) + "\r\n";
    if (!o.to.isEmpty()) h += "To: " + encodeAddressList(o.to, 4) + "\r\n";
    if (!o.cc.isEmpty()) h += "Cc: " + encodeAddressList(o.cc, 4) + "\r\n";
    h += "Subject: " + encodeHeaderText(o.subject, 9) + "\r\n";
    h += "Message-ID: " + messageId.toLatin1() + "\r\n";
    if (!o.inReplyTo.isEmpty()) h += "In-Reply-To: " + o.inReplyTo.toLatin1() + "\r\n";
    if (!o.references.isEmpty()) h += "References: " + encodeHeaderText(o.references, 12) + "\r\n";
    h += "MIME-Version: 1.0\r\n";
    return h;
}

QList<Address> parseAddresses(const QString &text)
{
    QStringList tokens;
    QString cur;
    bool quoted = false, angle = false;
    for (const QChar c : text) {
        if (c == '"') quoted = !quoted;
        else if (c == '<' && !quoted) angle = true;
        else if (c == '>' && !quoted) angle = false;
        if ((c == ',' || c == ';' || c == '\n') && !quoted && !angle) { tokens << cur; cur.clear(); continue; }
        cur += c;
    }
    tokens << cur;
    QList<Address> out;
    for (QString t : tokens) {
        t = t.trimmed();
        if (t.startsWith("mailto:", Qt::CaseInsensitive)) t = t.mid(7);
        if (t.isEmpty()) continue;
        Address a;
        const int lt = t.lastIndexOf('<'), gt = t.lastIndexOf('>');
        if (lt >= 0 && gt > lt) {
            a.email = t.mid(lt + 1, gt - lt - 1).trimmed();
            a.name = t.left(lt).trimmed();
            if (a.name.size() >= 2 && a.name.startsWith('"') && a.name.endsWith('"')) a.name = a.name.mid(1, a.name.size() - 2);
        } else {
            a.email = t;
        }
        out << a;
    }
    return out;
}

bool plausibleEmail(const QString &email)
{
    static const QRegularExpression re(R"re(^[^@\s<>()",;:\\\[\]]+@[^@\s<>()",;:\\\[\]]+\.[^@\s<>()",;:\\\[\].]+$)re");
    return re.match(email.trimmed()).hasMatch();
}

QString replySubject(const QString &subject)
{
    const QString s = subject.trimmed();
    if (s.startsWith("re:", Qt::CaseInsensitive)) return s;
    return "Re: " + s;
}

QString forwardSubject(const QString &subject)
{
    const QString s = subject.trimmed();
    if (s.startsWith("fwd:", Qt::CaseInsensitive) || s.startsWith("fw:", Qt::CaseInsensitive)) return s;
    return "Fwd: " + s;
}

QString quoted(const QString &plain, const Envelope &original)
{
    const QLocale uk(QLocale::English, QLocale::UnitedKingdom);
    QString out = "\n\n";
    if (original.date.isValid())
        out += QObject::tr("On %1, %2 wrote:").arg(uk.toString(original.date.toLocalTime(), "d MMM yyyy 'at' HH:mm"), original.from.display());
    else
        out += QObject::tr("%1 wrote:").arg(original.from.display());
    out += "\n";
    QStringList lines = plain.split('\n');
    while (!lines.isEmpty() && lines.last().trimmed().isEmpty()) lines.removeLast();
    for (QString l : lines) {
        if (l.endsWith('\r')) l.chop(1);
        out += (l.startsWith('>') ? ">" : "> ") + l + "\n";
    }
    return out;
}

QString forwardedHeader(const Envelope &original)
{
    const QLocale uk(QLocale::English, QLocale::UnitedKingdom);
    QStringList to;
    for (const Address &a : original.to) to << a.full();
    QString out = "\n\n" + QObject::tr("---------- Forwarded message ----------") + "\n";
    out += QObject::tr("From: %1").arg(original.from.full()) + "\n";
    if (original.date.isValid()) out += QObject::tr("Date: %1").arg(uk.toString(original.date.toLocalTime(), "d MMM yyyy 'at' HH:mm")) + "\n";
    out += QObject::tr("Subject: %1").arg(original.subject) + "\n";
    if (!to.isEmpty()) out += QObject::tr("To: %1").arg(to.join(", ")) + "\n";
    return out + "\n";
}
}
