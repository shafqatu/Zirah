#pragma once
// The rules for sending a person's key for them, and for a widget's requests
// (src/widgets/CONTRACT.md, "Keys for widgets"): one place, used by the
// courier (zirah-widget-net), the walled widget's own network, the widget
// host and their tests. Anything else that sends a key a person gave it for
// one site (Workflows' request box) can take the same rule: the key goes to
// that site only, over https, and never comes back to whoever asked.
//
// Qt Core only: no network here, only what may go and what comes back.
#include <QByteArray>
#include <QList>
#include <QPair>
#include <QSet>
#include <QString>
#include <QStringList>
#include <QUrl>

namespace zirah::widgetnet
{
using Header = QPair<QByteArray, QByteArray>;

// A host name a widget may reach: lowercase letters, digits, hyphens and
// dots, at least two parts, a top level that starts with a letter (so no
// address), 4–253 characters (the same as zwidget::isHost)
bool isHostName(const QString &name);
// A host a key may go to: isHostName() and no punycode label ("xn--"), so a
// look-alike name can't stand in for a real one on the card
bool isKeyHost(const QString &name);

// One "keys:" entry: "HOST HOW [LINK]"
struct KeySpec
{
    enum How { Bearer, Query, Header };
    QString host;
    How how = Bearer;
    QString name;    // Query: the parameter; Header: the header's name
    QString link;    // where to get one: https:// on host or a domain it is under; "" if none (or not that)
    // "HOST HOW LINK", as widgets.json keeps it
    QString text() const;
    // "bearer" | "query" | "header", as the courier's lines say it
    QString howWord() const;
    bool operator==(const KeySpec &o) const { return host == o.host && how == o.how && name == o.name && link == o.link; }
};
// One entry, against the widget's online list (the host must be in it)
bool parseKey(const QString &spec, const QStringList &online, KeySpec *out);
// Every valid entry, one per host, at most 4
QList<KeySpec> parseKeys(const QStringList &specs, const QStringList &online);
QStringList keyTexts(const QList<KeySpec> &keys);
// The courier's line ("bearer", "query", "header") back to a How; false if not one
bool howFromWord(const QString &word, KeySpec::How *how);

// A key a person may paste: printable ASCII without spaces, 8–4096 bytes
// (spaces and line breaks at either end are trimmed first)
QByteArray cleanKey(const QString &pasted);
bool isKey(const QByteArray &key);
// What a key's end may show: its last four characters, for a key of 16 or more; else ""
QString endingOf(const QByteArray &key);

// An address a widget may reach: https, an agreed host exactly (lower case,
// no trailing dot), no user@, port 443 or none
bool urlAllowed(const QUrl &url, const QStringList &online);
// GET, HEAD, POST
bool methodAllowed(const QByteArray &method);

// A widget's own header: a token name not on the list Zirah keeps for
// itself (Authorization, Cookie, Host, …), a value without line breaks, at
// most 1 KB. `keyHeader` (lower case) is the key's own header, if any, which
// the widget can't set either
bool headerAllowed(const QByteArray &name, const QByteArray &keyHeader = {});
bool headerValueAllowed(const QByteArray &value);
// The widget's headers as they may go: at most 16, the rest dropped
QList<Header> cleanHeaders(const QList<Header> &asked, const QByteArray &keyHeader = {});
// A reply's header the widget may see
bool replyHeaderKept(const QByteArray &name);

// The address with the key in it as a query parameter (one of that name
// already there is replaced)
QUrl withKeyInQuery(const QUrl &url, const QString &name, const QByteArray &key);
// The header and its value for a key sent as Bearer or as a header of its own
Header keyHeader(const KeySpec &spec, const QByteArray &key);

// Every way the key may come back in a reply: as it is, percent-encoded
// (upper and lower case), as JSON writes it (\/ and \u00XX), as HTML
// writes it, and inside base64 (plain and for addresses, at the three
// alignments)
QList<QByteArray> keyForms(const QByteArray &key);
// Each of them becomes "•••", and so does any run of 8 bytes of one in a
// row, in any case: a reply that holds a part of a key holds none of it.
// Made once for a set of forms (the courier: once for each "keys" line)
class Masker
{
public:
    Masker() = default;
    explicit Masker(const QList<QByteArray> &forms);
    QByteArray operator()(QByteArray data) const;
    // Whether `data` holds a key or a run of 8 bytes of one
    bool found(const QByteArray &data) const;
    void clear();
private:
    QList<QByteArray> m_forms;   // longest first
    QSet<quint64> m_runs;        // every 8 bytes in a row of one, in lower case
};
QByteArray masked(const QByteArray &data, const QList<QByteArray> &forms);
bool containsKey(const QByteArray &data, const QList<QByteArray> &forms);

// A redirect: where Location points from `from`; an empty URL when it can't be read
QUrl redirectTarget(const QUrl &from, const QByteArray &location);

// Sizes
constexpr qsizetype MaxBody = 64 * 1024;           // a request's body
constexpr qsizetype MaxReply = 8 * 1024 * 1024;    // a reply's body
constexpr int MaxKeys = 4;
constexpr int MaxRedirects = 5;
}
