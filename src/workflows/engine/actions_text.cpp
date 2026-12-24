// The Text boxes (0.9.7): Change text with its tools, Find and replace, Take
// part, Split into items, Join, Make text, and the clipboard. Text comes in
// as text or as a text file (textOf); it goes on as text.
#include "actions.h"

#include "catalog.h"

#include <QCollator>
#include <QCoreApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonParseError>
#include <QLocale>
#include <QRegularExpression>
#include <QSet>
#include <QStringDecoder>
#include <QUrl>
#include <QUrlQuery>
#include <QUuid>

namespace wf
{
namespace act
{
namespace
{
QStringList linesOf(const QString &t) { return t.split(QRegularExpression(QStringLiteral("\r?\n"))); }

// Tracking left on links that people share: utm_*, fbclid, gclid… (the link
// still opens the same page without them)
QString cleanLink(const QString &link)
{
    QUrl u(link.trimmed());
    if (!u.isValid() || u.scheme().isEmpty()) return link;
    static const QStringList drop{"fbclid", "gclid", "dclid", "gbraid", "wbraid", "msclkid", "mc_cid", "mc_eid", "igshid", "igsh", "yclid",
                                  "_hsenc", "_hsmi", "mkt_tok", "oly_anon_id", "oly_enc_id", "rb_clickid", "s_cid", "vero_id", "si", "ref_src", "ref_url"};
    QUrlQuery q(u);
    const auto items = q.queryItems(QUrl::FullyEncoded);
    QUrlQuery kept;
    for (const auto &kv : items) {
        const QString k = kv.first.toLower();
        if (k.startsWith(QLatin1String("utm_")) || drop.contains(k)) continue;
        kept.addQueryItem(kv.first, kv.second);
    }
    u.setQuery(kept.isEmpty() ? QString() : kept.toString(QUrl::FullyEncoded), QUrl::TolerantMode);
    if (u.fragment().startsWith(QLatin1String(":~:"))) u.setFragment(QString());   // text fragments
    return u.toString(QUrl::FullyEncoded);
}

QString titleCase(const QString &t)
{
    QString out = t.toLower();
    bool start = true;
    for (QChar &c : out) {
        if (c.isLetter() && start) c = c.toTitleCase();
        start = !(c.isLetterOrNumber() || c == u'\'' || c == u'’');
    }
    return out;
}
} // namespace

QStringList changeTools() { return {"json", "oneline", "b64dec", "b64enc", "link", "uuid", "upper", "lower", "title", "trim", "sort", "unique"}; }

QString changeText(const QString &tool, const QString &text, QString *error)
{
    const auto bad = [&](const QString &why) { if (error) *error = why; return QString(); };
    if (tool == QLatin1String("json")) {
        QJsonParseError pe;
        const QJsonDocument d = QJsonDocument::fromJson(text.toUtf8(), &pe);
        if (pe.error != QJsonParseError::NoError) return bad(tr("It isn’t JSON: %1 (at character %2)").arg(pe.errorString()).arg(pe.offset));
        return QString::fromUtf8(d.toJson(QJsonDocument::Indented)).trimmed();
    }
    if (tool == QLatin1String("oneline")) return text.simplified();
    if (tool == QLatin1String("b64dec")) {
        QByteArray in = text.trimmed().toLatin1();
        in.replace('\n', "").replace('\r', "").replace(' ', "");
        const bool url = in.contains('-') || in.contains('_');
        const auto r = QByteArray::fromBase64Encoding(in, (url ? QByteArray::Base64UrlEncoding : QByteArray::Base64Encoding) | QByteArray::AbortOnBase64DecodingErrors);
        if (!r) return bad(tr("It isn’t base64"));
        QStringDecoder dec(QStringDecoder::Utf8);
        const QString s = dec(*r);
        if (dec.hasError()) return bad(tr("What’s in it isn’t text (it may be a picture or a program)"));
        return s;
    }
    if (tool == QLatin1String("b64enc")) return QString::fromLatin1(text.toUtf8().toBase64());
    if (tool == QLatin1String("link")) {
        static const QRegularExpression links(QStringLiteral("https?://[^\\s<>\"']+"));
        QString out = text;
        // From the end, so the places found stay right
        QList<QRegularExpressionMatch> ms;
        for (auto it = links.globalMatch(text); it.hasNext();) ms.prepend(it.next());
        for (const auto &m : ms) out.replace(m.capturedStart(), m.capturedLength(), cleanLink(m.captured()));
        return out;
    }
    if (tool == QLatin1String("uuid")) return QUuid::createUuid().toString(QUuid::WithoutBraces);
    if (tool == QLatin1String("upper")) return QLocale().toUpper(text);
    if (tool == QLatin1String("lower")) return QLocale().toLower(text);
    if (tool == QLatin1String("title")) return titleCase(text);
    if (tool == QLatin1String("trim")) {
        QStringList out;
        for (const QString &l : linesOf(text)) {
            QString t = l;
            while (!t.isEmpty() && t.back().isSpace()) t.chop(1);
            if (t.isEmpty() && (out.isEmpty() || out.last().isEmpty())) continue;   // one empty line at most
            out.append(t);
        }
        while (!out.isEmpty() && out.last().isEmpty()) out.removeLast();
        // One line: the spaces before it go too (lines keep theirs: code's indents)
        if (out.size() == 1) out.first() = out.first().trimmed();
        return out.join(u'\n');
    }
    if (tool == QLatin1String("sort")) {
        QStringList l = linesOf(text);
        while (!l.isEmpty() && l.last().isEmpty()) l.removeLast();
        // Natural order (b2 before b10). In the C locale (LANG=C.UTF-8: a user service,
        // a bare Debian) Qt's collator only compares plainly, so there it sorts as English
        const QLocale here;
        QCollator c(here.language() == QLocale::C ? QLocale(QLocale::English) : here);
        c.setNumericMode(true);
        c.setCaseSensitivity(Qt::CaseInsensitive);
        std::stable_sort(l.begin(), l.end(), [&](const QString &a, const QString &b) { return c.compare(a, b) < 0; });
        return l.join(u'\n');
    }
    if (tool == QLatin1String("unique")) {
        QStringList out;
        QSet<QString> seen;
        for (const QString &l : linesOf(text))
            if (!seen.contains(l)) { seen.insert(l); out.append(l); }
        return out.join(u'\n');
    }
    return bad(tr("Zirah doesn’t know that text tool"));
}

namespace
{
QString toolLabel(const QString &tool)
{
    if (const Action *a = action(QStringLiteral("text.change")))
        for (const Field &f : a->fields)
            for (const QVariant &o : f.options)
                if (o.toMap().value("value").toString() == tool) return o.toMap().value("label").toString();
    return tool;
}

ActionOutcome change(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    QString tool = ctx.set.value("tool").toString();
    for (const Item &it : items) {
        const QString text = textOf(it);
        QString use = tool;
        if (tool == QLatin1String("ask")) {
            // Each tool's result, to pick from (those that don't work for it left out)
            QJsonArray options;
            for (const QString &t : changeTools()) {
                QString err;
                const QString r = changeText(t, text, &err);
                if (!err.isEmpty() || (r == text && t != QLatin1String("uuid"))) continue;
                options.append(QJsonObject{{"value", t}, {"label", toolLabel(t)}, {"preview", r.left(600)}});
            }
            if (options.isEmpty()) { o.yes.append(textFrom(it, text)); ctx.log = tr("No tool changes it"); continue; }
            if (ctx.tryOnly) {
                use = options.first().toObject().value("value").toString();
                ctx.result->notes.append(tr("It would ask which, with what each one gives"));
            } else {
                QJsonObject answer;
                ActionOutcome a = ask(ctx, QStringLiteral("ask"), {{"kind", "pick"}, {"title", ctx.flowName}, {"question", tr("What should it do with the text?")},
                                                                  {"text", text.left(2000)}, {"options", options}}, &answer);
                if (!a.error.isEmpty()) return a;
                use = answer.value("choice").toString();
                if (!changeTools().contains(use)) return fail(tr("That isn’t one of the choices"), QStringLiteral("refused"));
            }
        }
        QString err;
        const QString out = changeText(use, text, &err);
        if (!err.isEmpty()) return fail(err);
        ctx.log = toolLabel(use) + QStringLiteral(": ") + out.left(200);
        Item t = textFrom(it, out);
        t.details.insert(QStringLiteral("tool"), use);
        o.yes.append(t);
        if (ctx.result->samples.isEmpty()) ctx.result->samples.append(QVariantMap{{"text", out.left(400)}, {"before", text.left(200)}});
    }
    return o;
}

ActionOutcome replace(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString find = ctx.set.value("find").toString(), with = ctx.set.value("with").toString();
    if (find.isEmpty()) return fail(tr("Find and replace has nothing to find yet"), QStringLiteral("refused"));
    const bool cs = ctx.set.value("case").toBool();
    QRegularExpression re;
    if (ctx.set.value("pattern").toBool()) {
        re = QRegularExpression(find, cs ? QRegularExpression::NoPatternOption : QRegularExpression::CaseInsensitiveOption);
        if (!re.isValid()) return fail(tr("The pattern doesn’t work: %1").arg(re.errorString()), QStringLiteral("refused"));
    }
    for (const Item &it : items) {
        QString t = textOf(it);
        int n = 0;
        if (re.isValid() && !re.pattern().isEmpty()) {
            for (auto m = re.globalMatch(t); m.hasNext(); m.next()) ++n;
            t.replace(re, with);
        } else {
            n = int(t.count(find, cs ? Qt::CaseSensitive : Qt::CaseInsensitive));
            t.replace(find, with, cs ? Qt::CaseSensitive : Qt::CaseInsensitive);
        }
        Item out = textFrom(it, t);
        out.details.insert(QStringLiteral("replaced"), n);
        ctx.log = tr("%1 replaced").arg(n);
        o.yes.append(out);
    }
    return o;
}

ActionOutcome pick(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString mode = ctx.set.value("mode").toString();
    const int n = qMax(1, ctx.set.value("lines").toInt());
    const QString has = ctx.set.value("has").toString();
    for (const Item &it : items) {
        QStringList l = linesOf(textOf(it));
        if (!l.isEmpty() && l.last().isEmpty()) l.removeLast();
        QStringList out;
        if (mode == QLatin1String("first")) out = l.mid(0, n);
        else if (mode == QLatin1String("last")) out = l.mid(qMax(0, int(l.size()) - n));
        else {
            const bool with = mode == QLatin1String("with");
            for (const QString &line : l)
                if (has.isEmpty() || line.contains(has, Qt::CaseInsensitive) == with) out.append(line);
        }
        Item t = textFrom(it, out.join(u'\n'));
        t.details.insert(QStringLiteral("lines"), int(out.size()));
        ctx.log = tr("%1 of %2 lines").arg(out.size()).arg(l.size());
        o.yes.append(t);
    }
    return o;
}

ActionOutcome split(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString by = ctx.set.value("by").toString();
    const bool skipEmpty = ctx.set.value("skipEmpty").toBool();
    constexpr int kMost = 5000;
    for (const Item &it : items) {
        const QString text = textOf(it);
        QStringList parts;
        if (by == QLatin1String("blank")) parts = text.split(QRegularExpression(QStringLiteral("\r?\n[ \t]*\r?\n")));
        else if (by == QLatin1String("comma")) parts = text.split(u',');
        else if (by == QLatin1String("own")) {
            const QString sep = ctx.set.value("sep").toString();
            parts = sep.isEmpty() ? QStringList{text} : text.split(sep);
        } else parts = linesOf(text);
        int k = 0;
        for (QString p : parts) {
            if (by != QLatin1String("lines")) p = p.trimmed();
            if (skipEmpty && p.trimmed().isEmpty()) continue;
            if (k == kMost) { ctx.result->notes.append(tr("Only the first %1 parts went on").arg(kMost)); break; }
            Item t = textFrom(it, p);
            t.details.insert(QStringLiteral("part"), ++k);
            o.yes.append(t);
        }
        ctx.log = tr("%1 parts").arg(k);
    }
    return o;
}

ActionOutcome join(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    if (items.isEmpty()) return o;
    const QString by = ctx.set.value("by").toString();
    const QString sep = by == QLatin1String("blank") ? QStringLiteral("\n\n") : by == QLatin1String("comma") ? QStringLiteral(", ")
                      : by == QLatin1String("space") ? QStringLiteral(" ") : QStringLiteral("\n");
    QStringList all;
    for (const Item &it : items) all.append(textOf(it));
    Item t = textFrom(items.first(), all.join(sep));
    t.details.insert(QStringLiteral("joined"), int(items.size()));
    ctx.log = tr("%1 joined").arg(items.size());
    o.yes.append(t);
    return o;
}

ActionOutcome make(ActionContext &ctx, const QList<Item> &items)
{
    ActionOutcome o;
    const QString text = ctx.set.value("text").toString();
    for (int k = 0; k < items.size(); ++k) {
        const Item &it = items.at(k);
        const QString made = fillDetails(text, it, ctx.first + k + 1, qMax(ctx.total, int(items.size())));
        o.yes.append(textFrom(it, made));
        ctx.log = made.left(200);
    }
    return o;
}

ActionOutcome clipboard(ActionContext &ctx, const QList<Item> &items, bool get)
{
    ActionOutcome o;
    if (get) {
        // A try never reads it: a try also runs workflows that aren't allowed
        // (someone else's, view only), and those never see the clipboard
        if (ctx.tryOnly) {
            ctx.result->notes.append(tr("It would take what you copied last"));
            const Item from = items.isEmpty() ? Item::go() : items.first();
            Item t = textFrom(from, tr("(what you copied last)"));
            if (from.isGo()) t.stem = tr("Copied");
            o.yes.append(t);
            return o;
        }
        QJsonObject answer;
        ActionOutcome a = ask(ctx, QStringLiteral("clipboard.get"), {}, &answer);
        if (!a.error.isEmpty()) return a;
        const QString text = answer.value("text").toString();
        const Item from = items.isEmpty() ? Item::go() : items.first();
        Item t = textFrom(from, text);
        if (from.isGo()) t.stem = tr("Copied");
        ctx.log = QCoreApplication::translate("workflows", "%n character(s)", nullptr, int(text.size()));   // never the text: runs are kept on disk
        o.yes.append(t);
        return o;
    }
    QStringList all;
    for (const Item &it : items) all.append(it.isFile() && kindOfItem(it) != QLatin1String("text") ? it.path : textOf(it));
    const QString text = all.join(u'\n');
    if (ctx.tryOnly) {
        ctx.result->notes.append(tr("“%1” would be put on the clipboard").arg(text.left(80)));
        o.yes = items;
        return o;
    }
    ActionOutcome a = ask(ctx, QStringLiteral("clipboard.set"), {{"text", text}}, nullptr);
    if (!a.error.isEmpty()) return a;
    ctx.log = QCoreApplication::translate("workflows", "%n character(s)", nullptr, int(text.size()));
    o.yes = items;
    return o;
}
} // namespace

ActionOutcome textAction(ActionContext &ctx, const QList<Item> &items)
{
    const QString id = ctx.node->action;
    if (id == QLatin1String("text.change")) return change(ctx, items);
    if (id == QLatin1String("text.replace")) return replace(ctx, items);
    if (id == QLatin1String("text.pick")) return pick(ctx, items);
    if (id == QLatin1String("text.split")) return split(ctx, items);
    if (id == QLatin1String("text.join")) return join(ctx, items);
    if (id == QLatin1String("text.make")) return make(ctx, items);
    if (id == QLatin1String("clip.get")) return clipboard(ctx, items, true);
    if (id == QLatin1String("clip.put")) return clipboard(ctx, items, false);
    return fail(tr("Zirah doesn’t know the action “%1”").arg(id), QStringLiteral("refused"));
}
}
}
