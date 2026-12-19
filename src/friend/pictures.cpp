// SPDX-License-Identifier: GPL-3.0-or-later
#include "pictures.h"

#include <QCollator>
#include <QCoreApplication>
#include <QFile>
#include <QHash>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLocale>
#include <QPainter>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSvgRenderer>

#include <algorithm>
#ifdef FERRIX_FRIEND_ICU
#include <unicode/rbnf.h>
#endif

static void initPictures() { Q_INIT_RESOURCE(friendpictures); }

namespace friendpictures
{
namespace
{
struct Drawing {
    QByteArray hue, b, a, c;
};

const QHash<QString, Drawing> &drawings()
{
    static const QHash<QString, Drawing> all = [] {
        initPictures();
        QHash<QString, Drawing> h;
        QFile f(QStringLiteral(":/friend/pictures.json"));
        if (f.open(QIODevice::ReadOnly)) {
            const QJsonArray list = QJsonDocument::fromJson(f.readAll()).array();
            for (const QJsonValue &v : list) {
                const QJsonObject o = v.toObject();
                h.insert(o[u"id"].toString(), {o[u"hue"].toString().toUtf8(), o[u"b"].toString().toUtf8(), o[u"a"].toString().toUtf8(), o[u"c"].toString().toUtf8()});
            }
        }
        return h;
    }();
    return all;
}

// For comparing what was typed: no capitals, accents, spaces or marks
QString plain(const QString &s)
{
    QString out;
    const QList<uint> all = s.normalized(QString::NormalizationForm_KD).toCaseFolded().toUcs4();
    for (const uint c : all) {
        if (QChar::isLetterOrNumber(c)) out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&c), 1);
        // (the vowel signs of Hindi, Bengali … are part of the word; Arabic's and Latin's marks aren't)
        else if (QChar::category(c) == QChar::Mark_SpacingCombining || (QChar::isMark(c) && c >= 0x0900 && c <= 0x0DFF)) out += QString::fromUcs4(reinterpret_cast<const char32_t *>(&c), 1);
    }
    return out;
}

struct Entry {
    QString id, name, local, english;
};

const QList<Entry> &entries()
{
    static const QList<Entry> all = [] {
        QList<Entry> l;
        for (const Name &n : kNames) {
            const QString id = QString::fromLatin1(n.id), local = name(id);
            l.append({id, local, plain(local), plain(QString::fromUtf8(n.english))});
        }
        QCollator order;
        std::sort(l.begin(), l.end(), [&](const Entry &a, const Entry &b) { return order.compare(a.name, b.name) < 0; });
        return l;
    }();
    return all;
}
}

QString name(const QString &id)
{
    const auto *n = std::find_if(std::begin(kNames), std::end(kNames), [&](const Name &x) { return id == QLatin1String(x.id); });
    return n == std::end(kNames) ? QString() : QCoreApplication::translate("FriendPictures", n->english);
}

QStringList matching(const QString &typed)
{
    const QString t = plain(typed);
    QStringList first, rest;
    for (const Entry &e : entries()) {
        if (t.isEmpty() || e.local.startsWith(t) || e.english.startsWith(t) || e.id.startsWith(t)) first << e.id;
        else if (t.size() > 1 && (e.local.contains(t) || e.english.contains(t))) rest << e.id;
    }
    return first + rest;
}

QString exactly(const QString &typed)
{
    const QString t = plain(typed);
    if (t.isEmpty()) return {};
    for (const Entry &e : entries())
        if (e.local == t) return e.id;
    for (const Entry &e : entries())
        if (e.id == t || e.english == t) return e.id;
    return {};
}

QStringList code(const QString &words)
{
    if (words.size() > 400) return {};
    // As a link has it, by the pictures' ids: they mean the same everywhere ("sun" is a hedgehog in Hungarian)
    static const QRegularExpression asLink(QStringLiteral("(?:^|[#\\s])([0-9]{1,6})-([a-z0-9]{2,16})-([a-z0-9]{2,16})-([a-z0-9]{2,16})\\s*$"));
    if (const auto m = asLink.match(words); m.hasMatch() && known(m.captured(2)) && known(m.captured(3)) && known(m.captured(4)))
        return {m.captured(1), m.captured(2), m.captured(3), m.captured(4)};
    QString number;
    qsizetype i = 0;
    while (i < words.size() && words[i].digitValue() < 0) ++i;
    for (; i < words.size() && words[i].digitValue() >= 0; ++i) number += QChar(u'0' + words[i].digitValue());
    if (number.isEmpty() || number.size() > 6) return {};
    // Words between anything that isn't one; a name may be two of them ("bow tie")
    QStringList parts;
    QString part;
    for (const QChar c : words.mid(i)) {
        if (c.isSpace() || c == u',' || c == u'،' || c == u'、' || c == u'。' || c == u'-' || c == u'.' || c == u'·' || c == u'(' || c == u')' || c == u';' || c == u':') {
            if (!part.isEmpty()) parts << part;
            part.clear();
        } else part += c;
    }
    if (!part.isEmpty()) parts << part;
    QStringList out{number};
    for (qsizetype p = 0; p < parts.size() && out.size() < 4;) {
        QString found;
        for (int take = int(qMin<qsizetype>(4, parts.size() - p)); take > 0 && found.isEmpty(); --take) {
            found = exactly(parts.mid(p, take).join(u' '));
            if (!found.isEmpty()) p += take;
        }
        if (found.isEmpty()) return {};
        out << found;
    }
    return out.size() == 4 ? out : QStringList();
}

QString spoken(int number)
{
#ifdef FERRIX_FRIEND_ICU
    UErrorCode error = U_ZERO_ERROR;
    const QString language = QLocale().bcp47Name();
    icu::RuleBasedNumberFormat f(icu::URBNF_SPELLOUT, icu::Locale::forLanguageTag(language.toStdString(), error), error);
    if (U_FAILURE(error)) return {};
    // (a language ICU can't spell falls back to the root's digits, or to English)
    UErrorCode e2 = U_ZERO_ERROR;
    const icu::Locale used = f.getLocale(ULOC_VALID_LOCALE, e2);
    if (U_FAILURE(e2) || QString::fromLatin1(used.getLanguage()) != language.section(u'-', 0, 0)) return {};
    icu::UnicodeString text;
    f.format(int32_t(number), text);
    const QString out = QString::fromUtf16(reinterpret_cast<const char16_t *>(text.getBuffer()), text.length()).remove(QChar(0x00AD));
    for (QChar c : out)
        if (c.isDigit()) return {};
    return out;
#else
    Q_UNUSED(number)
    return {};
#endif
}

QString words(const QString &number, const QStringList &ids)
{
    QStringList local, english;
    for (const QString &id : ids) {
        local << name(id);
        english << id;
    }
    const QString here = number + u' ' + local.join(u' '), there = number + u' ' + english.join(u' ');
    bool same = true;
    for (const QString &id : ids)
        for (const Name &n : kNames)
            if (id == QLatin1String(n.id)) same = same && name(id) == QString::fromUtf8(n.english);
    return same ? here : here + QStringLiteral(" (") + there + u')';
}

QString hue(const QString &id) { return QString::fromLatin1(drawings().value(id).hue); }

QImage Provider::requestImage(const QString &request, QSize *size, const QSize &wanted)
{
    const QStringList p = request.split(u'/');
    const Drawing d = drawings().value(p.value(0));
    const auto colour = [](const QString &s) {
        const QColor c(u'#' + s);
        return (c.isValid() ? c : QColor(Qt::gray)).name().toLatin1();
    };
    const QByteArray fill = colour(p.value(1)), light = colour(p.value(2)), line = colour(p.value(3));
    const QByteArray svg = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'><g stroke='" + line + "' stroke-width='2.4' stroke-linejoin='round'><path d='" + d.b
                           + "' fill='" + light + "'/><path d='" + d.a + "' fill='" + fill + "'/></g><path d='" + d.c + "' fill='none' stroke='" + line
                           + "' stroke-width='5' stroke-linecap='round' stroke-linejoin='round'/></svg>";
    const QSize s(wanted.width() > 0 ? qMin(wanted.width(), 1024) : 116, wanted.height() > 0 ? qMin(wanted.height(), 1024) : 116);
    QImage image(s, QImage::Format_ARGB32_Premultiplied);
    image.fill(Qt::transparent);
    QPainter painter(&image);
    QSvgRenderer(svg).render(&painter);
    if (size) *size = s;
    return image;
}
}
