#include "codes.h"

#include <QCoreApplication>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

#include <cmath>

namespace Cam::Codes
{
namespace
{
QString tr(const char *s, const char *c = nullptr, int n = -1) { return QCoreApplication::translate("Cam::Codes", s, c, n); }

QVariantMap line(const QString &k, const QString &v, const QVariant &good = QVariant())
{
    return {{"k", k}, {"v", v}, {"good", good}};
}

// "A;B\;C" fields of WIFI: and MECARD:, with \ escapes
QMap<QString, QString> fields(const QString &body)
{
    QMap<QString, QString> out;
    QString key, value;
    bool inValue = false, escaped = false;
    for (const QChar c : body) {
        if (escaped) {
            (inValue ? value : key) += c;
            escaped = false;
        } else if (c == u'\\') {
            escaped = true;
        } else if (!inValue && c == u':') {
            inValue = true;
        } else if (c == u';') {
            if (!key.isEmpty()) out.insert(key.trimmed().toUpper(), value);
            key.clear();
            value.clear();
            inValue = false;
        } else {
            (inValue ? value : key) += c;
        }
    }
    if (!key.isEmpty() && inValue) out.insert(key.trimmed().toUpper(), value);
    return out;
}

// Unfolded vCard/iCalendar lines: NAME;PARAMS:VALUE → (NAME, VALUE)
QList<QPair<QString, QString>> contentLines(const QString &text)
{
    QString unfolded = text;
    unfolded.replace(QStringLiteral("\r\n"), QStringLiteral("\n"));
    unfolded.replace(QRegularExpression(QStringLiteral("\n[ \t]")), QString());
    QList<QPair<QString, QString>> out;
    for (const QString &l : unfolded.split(u'\n', Qt::SkipEmptyParts)) {
        const int colon = l.indexOf(u':');
        if (colon <= 0) continue;
        QString name = l.left(colon).section(u';', 0, 0).toUpper();
        if (name.contains(u'.')) name = name.section(u'.', 1);   // item1.TEL
        QString value = l.mid(colon + 1).trimmed();
        value.replace(QStringLiteral("\\n"), QStringLiteral(" ")).replace(QStringLiteral("\\,"), QStringLiteral(",")).replace(QStringLiteral("\\;"), QStringLiteral(";"));
        out.append({name, value});
    }
    return out;
}

QString initials(const QString &name)
{
    QString out;
    for (const QString &w : name.split(u' ', Qt::SkipEmptyParts))
        if (out.size() < 2 && w.at(0).isLetter()) out += w.at(0).toUpper();
    return out;
}

const QStringList kShorteners = {
    QStringLiteral("bit.ly"), QStringLiteral("t.co"), QStringLiteral("tinyurl.com"), QStringLiteral("goo.gl"), QStringLiteral("ow.ly"),
    QStringLiteral("is.gd"), QStringLiteral("buff.ly"), QStringLiteral("rebrand.ly"), QStringLiteral("cutt.ly"), QStringLiteral("shorturl.at"),
    QStringLiteral("s.id"), QStringLiteral("t.ly"), QStringLiteral("rb.gy"), QStringLiteral("tiny.cc"), QStringLiteral("bl.ink"),
    QStringLiteral("lnkd.in"), QStringLiteral("qrco.de"), QStringLiteral("qr.io"), QStringLiteral("v.gd"), QStringLiteral("shorturl.com"),
};
}

QVariantMap checkAddress(const QString &address)
{
    const QUrl url(address.trimmed(), QUrl::StrictMode);
    QVariantMap out;
    if (!url.isValid() || url.host().isEmpty()) return out;
    const QString shown = url.host(QUrl::FullyDecoded);
    const QString ace = QString::fromLatin1(QUrl::toAce(shown));
    // Look-alike letters: a name written with other scripts' letters (Cyrillic а for a…), which
    // browsers show in "xn--" form; spelled out so the difference shows
    bool lookAlike = ace.contains(QLatin1String("xn--"));
    for (const QChar c : shown)
        if (c.unicode() > 0x7F) lookAlike = true;
    QString spelled;
    if (lookAlike) {
        QStringList letters;
        for (const QChar c : shown) {
            if (c.unicode() <= 0x7F) letters << QString(c);
            else letters << QStringLiteral("%1 (U+%2)").arg(c).arg(c.unicode(), 4, 16, QLatin1Char('0')).toUpper();
        }
        spelled = letters.join(u' ');
    }
    const QString host = ace.toLower();
    bool shortLink = false;
    for (const QString &s : kShorteners)
        if (host == s || host.endsWith(u'.' + s)) shortLink = true;
    const bool encrypted = url.scheme().compare(QLatin1String("https"), Qt::CaseInsensitive) == 0;
    out = {{"host", lookAlike ? ace : shown.toLower()}, {"shown", shown}, {"full", url.toString(QUrl::FullyEncoded)},
           {"encrypted", encrypted}, {"lookAlike", lookAlike}, {"spelled", spelled}, {"shortLink", shortLink},
           {"ok", encrypted && !lookAlike && !shortLink}};
    return out;
}

QString mecardToVcard(const QString &mecard)
{
    const QMap<QString, QString> f = fields(mecard.mid(mecard.indexOf(u':') + 1));
    QStringList v{QStringLiteral("BEGIN:VCARD"), QStringLiteral("VERSION:3.0")};
    QString n = f.value(QStringLiteral("N"));
    QString fn = n;
    if (n.contains(u',')) fn = n.section(u',', 1).trimmed() + u' ' + n.section(u',', 0, 0).trimmed();
    auto esc = [](QString s) { return s.replace(u'\\', QStringLiteral("\\\\")).replace(u',', QStringLiteral("\\,")).replace(u';', QStringLiteral("\\;")); };
    v << QStringLiteral("FN:") + esc(fn.trimmed());
    v << QStringLiteral("N:") + (n.contains(u',') ? esc(n.section(u',', 0, 0).trimmed()) + u';' + esc(n.section(u',', 1).trimmed()) : esc(fn) + u';') + QStringLiteral(";;;");
    if (f.contains(QStringLiteral("ORG"))) v << QStringLiteral("ORG:") + esc(f.value(QStringLiteral("ORG")));
    if (f.contains(QStringLiteral("TEL"))) v << QStringLiteral("TEL:") + f.value(QStringLiteral("TEL"));
    if (f.contains(QStringLiteral("EMAIL"))) v << QStringLiteral("EMAIL:") + f.value(QStringLiteral("EMAIL"));
    if (f.contains(QStringLiteral("URL"))) v << QStringLiteral("URL:") + f.value(QStringLiteral("URL"));
    if (f.contains(QStringLiteral("ADR"))) v << QStringLiteral("ADR:;;") + esc(f.value(QStringLiteral("ADR"))) + QStringLiteral(";;;;");
    if (f.contains(QStringLiteral("NOTE"))) v << QStringLiteral("NOTE:") + esc(f.value(QStringLiteral("NOTE")));
    v << QStringLiteral("END:VCARD");
    return v.join(QStringLiteral("\r\n")) + QStringLiteral("\r\n");
}

QVariantMap describe(const QString &input, const QString &format)
{
    const QString text = input.trimmed();
    const QString upper = text.left(16).toUpper();
    QVariantMap out{{"raw", input}, {"format", format}};
    const bool qr = format.contains(QLatin1String("QR")) || format.contains(QLatin1String("Aztec")) || format.contains(QLatin1String("DataMatrix"))
                    || format.contains(QLatin1String("Data Matrix")) || format.contains(QLatin1String("PDF417"));

    // ---- Wi-Fi
    if (upper.startsWith(QLatin1String("WIFI:"))) {
        const QMap<QString, QString> f = fields(text.mid(5));
        const QString ssid = f.value(QStringLiteral("S"));
        QString t = f.value(QStringLiteral("T")).toUpper();
        const bool open = t.isEmpty() || t == QLatin1String("NOPASS");
        const QString security = open ? tr("None: anyone nearby can see what's sent")
                                 : t == QLatin1String("WEP") ? tr("WEP: old and easily broken")
                                 : t == QLatin1String("SAE") || t == QLatin1String("WPA3") ? tr("WPA3: the password stays hidden")
                                                                                           : tr("WPA2: the password stays hidden");
        out.insert({{"kind", "wifi"}, {"kindLabel", tr("Wi-Fi network")}, {"title", ssid.isEmpty() ? tr("A Wi-Fi network") : ssid},
                    {"ssid", ssid}, {"open", open}, {"hidden", f.value(QStringLiteral("H")).compare(QLatin1String("true"), Qt::CaseInsensitive) == 0},
                    {"lines", QVariantList{line(tr("Network"), ssid), line(tr("Security"), security, !open && t != QLatin1String("WEP")),
                                           line(tr("If unsure"), tr("A code on a wall can be anyone's. Join only a network you expect here."))}}});
        return out;
    }
    // ---- Web addresses
    if (upper.startsWith(QLatin1String("HTTP://")) || upper.startsWith(QLatin1String("HTTPS://")) || upper.startsWith(QLatin1String("URLTO:"))) {
        const QString address = upper.startsWith(QLatin1String("URLTO:")) ? text.mid(6) : text;
        const QVariantMap c = checkAddress(address);
        if (!c.isEmpty()) {
            QVariantList lines;
            lines << line(tr("Encrypted"), c.value("encrypted").toBool() ? tr("Yes: https") : tr("No: plain http, others on the network can read it"), c.value("encrypted"));
            lines << line(tr("Look-alike letters"), c.value("lookAlike").toBool() ? tr("Yes: %1").arg(c.value("spelled").toString()) : tr("None: spelled as it shows"),
                          !c.value("lookAlike").toBool());
            lines << line(tr("Short link"), c.value("shortLink").toBool() ? tr("Yes: it hides where it goes") : tr("No: this is where it goes"),
                          !c.value("shortLink").toBool());
            out.insert(c);
            out.insert({{"kind", "url"}, {"kindLabel", tr("Web address")}, {"title", tr("Open this page?")}, {"lines", lines}, {"address", c.value("full")}});
            return out;
        }
    }
    // ---- Contacts
    if (upper.startsWith(QLatin1String("BEGIN:VCARD")) || upper.startsWith(QLatin1String("MECARD:"))) {
        const QString vcard = upper.startsWith(QLatin1String("MECARD:")) ? mecardToVcard(text) : text;
        QString name, org, title, url;
        QStringList phones, emails;
        for (const auto &[k, v] : contentLines(vcard)) {
            if (k == QLatin1String("FN")) name = v;
            else if (k == QLatin1String("N") && name.isEmpty()) name = (v.section(u';', 1, 1) + u' ' + v.section(u';', 0, 0)).trimmed();
            else if (k == QLatin1String("ORG")) org = v.section(u';', 0, 0);
            else if (k == QLatin1String("TITLE")) title = v;
            else if (k == QLatin1String("TEL")) phones << v.section(u':', -1);
            else if (k == QLatin1String("EMAIL")) emails << v;
            else if (k == QLatin1String("URL")) url = v;
        }
        QVariantList lines;
        for (const QString &p : phones) lines << line(tr("Phone"), p);
        for (const QString &e : emails) lines << line(tr("Email"), e);
        if (!url.isEmpty()) lines << line(tr("Website"), url);
        out.insert({{"kind", "contact"}, {"kindLabel", tr("Contact card")}, {"title", name.isEmpty() ? tr("Someone") : name},
                    {"name", name}, {"org", QStringList{org, title}.filter(QRegularExpression(QStringLiteral("\\S"))).join(QStringLiteral(" · "))},
                    {"initials", initials(name)}, {"lines", lines}, {"vcard", vcard}});
        return out;
    }
    // ---- Calendar events
    if (upper.startsWith(QLatin1String("BEGIN:VEVENT")) || upper.startsWith(QLatin1String("BEGIN:VCALENDAR"))) {
        QString summary, start, location;
        for (const auto &[k, v] : contentLines(text)) {
            if (k == QLatin1String("SUMMARY") && summary.isEmpty()) summary = v;
            else if (k == QLatin1String("DTSTART") && start.isEmpty()) start = v;
            else if (k == QLatin1String("LOCATION") && location.isEmpty()) location = v;
        }
        QString when = start;
        const QRegularExpression dt(QStringLiteral("^(\\d{4})(\\d{2})(\\d{2})(?:T(\\d{2})(\\d{2}))?"));
        if (const auto m = dt.match(start); m.hasMatch())
            when = m.captured(4).isEmpty() ? QStringLiteral("%1-%2-%3").arg(m.captured(1), m.captured(2), m.captured(3))
                                           : QStringLiteral("%1-%2-%3 %4:%5").arg(m.captured(1), m.captured(2), m.captured(3), m.captured(4), m.captured(5));
        QString ics = text;
        if (upper.startsWith(QLatin1String("BEGIN:VEVENT")))
            ics = QStringLiteral("BEGIN:VCALENDAR\r\nVERSION:2.0\r\nPRODID:-//Zirah//Camera//EN\r\n") + text.trimmed() + QStringLiteral("\r\nEND:VCALENDAR\r\n");
        QVariantList lines{line(tr("When"), when)};
        if (!location.isEmpty()) lines << line(tr("Where"), location);
        out.insert({{"kind", "event"}, {"kindLabel", tr("Calendar event")}, {"title", summary.isEmpty() ? tr("An event") : summary},
                    {"lines", lines}, {"ics", ics}});
        return out;
    }
    // ---- Phone, text, email
    if (upper.startsWith(QLatin1String("TEL:"))) {
        const QString n = text.mid(4);
        out.insert({{"kind", "phone"}, {"kindLabel", tr("Phone number")}, {"title", n}, {"lines", QVariantList{line(tr("Number"), n)}}, {"copy", n}});
        return out;
    }
    if (upper.startsWith(QLatin1String("SMS:")) || upper.startsWith(QLatin1String("SMSTO:"))) {
        const QString rest = text.mid(text.indexOf(u':') + 1);
        const QString n = rest.section(QRegularExpression(QStringLiteral("[:?]")), 0, 0);
        QString body = rest.mid(n.size() + 1);
        if (body.startsWith(QLatin1String("body="), Qt::CaseInsensitive)) body = QUrl::fromPercentEncoding(body.mid(5).toUtf8());
        out.insert({{"kind", "sms"}, {"kindLabel", tr("Text message")}, {"title", n},
                    {"lines", QVariantList{line(tr("To"), n), line(tr("Message"), body)}}, {"copy", body.isEmpty() ? n : body}});
        return out;
    }
    if (upper.startsWith(QLatin1String("MAILTO:")) || upper.startsWith(QLatin1String("MATMSG:"))) {
        QString to, subject;
        if (upper.startsWith(QLatin1String("MATMSG:"))) {
            const QMap<QString, QString> f = fields(text.mid(7));
            to = f.value(QStringLiteral("TO"));
            subject = f.value(QStringLiteral("SUB"));
        } else {
            const QUrl u(text);
            to = u.path();
            subject = QUrlQuery(u).queryItemValue(QStringLiteral("subject"), QUrl::FullyDecoded);
        }
        QVariantList lines{line(tr("To"), to)};
        if (!subject.isEmpty()) lines << line(tr("Subject"), subject);
        out.insert({{"kind", "email"}, {"kindLabel", tr("Email address")}, {"title", to}, {"lines", lines}, {"copy", to},
                    {"mailto", QStringLiteral("mailto:") + to + (subject.isEmpty() ? QString() : QStringLiteral("?subject=") + QString::fromLatin1(QUrl::toPercentEncoding(subject)))}});
        return out;
    }
    // ---- Places
    if (upper.startsWith(QLatin1String("GEO:"))) {
        const QStringList ll = text.mid(4).section(u'?', 0, 0).split(u',');
        bool okLat = false, okLon = false;
        const double lat = ll.value(0).toDouble(&okLat), lon = ll.value(1).toDouble(&okLon);
        if (okLat && okLon && std::abs(lat) <= 90 && std::abs(lon) <= 180) {
            const QString where = QStringLiteral("%1° %2, %3° %4").arg(std::abs(lat), 0, 'f', 4).arg(lat >= 0 ? tr("N") : tr("S"))
                                      .arg(std::abs(lon), 0, 'f', 4).arg(lon >= 0 ? tr("E") : tr("W"));
            out.insert({{"kind", "place"}, {"kindLabel", tr("Place")}, {"title", where}, {"lines", QVariantList{line(tr("Where"), where)}},
                        {"map", QStringLiteral("https://www.openstreetmap.org/?mlat=%1&mlon=%2#map=16/%1/%2").arg(lat, 0, 'f', 5).arg(lon, 0, 'f', 5)},
                        {"copy", QStringLiteral("%1, %2").arg(lat, 0, 'f', 6).arg(lon, 0, 'f', 6)}});
            return out;
        }
    }
    // ---- Sign-in secrets (two-step codes)
    if (upper.startsWith(QLatin1String("OTPAUTH://"))) {
        const QUrl u(text);
        const QString label = QUrl::fromPercentEncoding(u.path().mid(1).toUtf8());
        const QString issuer = QUrlQuery(u).queryItemValue(QStringLiteral("issuer"), QUrl::FullyDecoded);
        out.insert({{"kind", "secret"}, {"kindLabel", tr("Sign-in secret (two-step codes)")},
                    {"title", issuer.isEmpty() ? (label.isEmpty() ? tr("An account") : label) : issuer},
                    {"lines", QVariantList{line(tr("Account"), label.isEmpty() ? tr("Not named") : label),
                                           line(tr("The secret"), tr("Hidden. Copy it only into your sign-in codes app."), true)}},
                    {"copy", text}, {"private", true}});
        return out;
    }
    // ---- Barcodes and plain text
    static const QRegularExpression links(QStringLiteral("(https?://|www\\.)\\S+"), QRegularExpression::CaseInsensitiveOption);
    int addresses = 0;
    for (auto it = links.globalMatch(text); it.hasNext(); it.next()) ++addresses;
    if (!qr) {
        out.insert({{"kind", "barcode"}, {"kindLabel", tr("Barcode")}, {"title", text},
                    {"lines", QVariantList{line(tr("Kind"), format), line(tr("Length"), tr("%n character(s)", nullptr, int(text.size())))}}, {"copy", text}});
        return out;
    }
    out.insert({{"kind", "text"}, {"kindLabel", tr("Text")}, {"title", text.size() > 40 ? text.left(38) + QStringLiteral("…") : text}, {"text", text},
                {"lines", QVariantList{line(tr("Length"), tr("%n character(s)", nullptr, int(text.size()))),
                                       line(tr("Addresses in it"), addresses ? tr("%n (not opened)", nullptr, addresses) : tr("None"), addresses == 0)}},
                {"copy", text}});
    return out;
}
}
