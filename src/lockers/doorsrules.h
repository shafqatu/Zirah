#pragma once
// The doors in a Linux box's walls (Lockers, 0.9.7; the board "Doors for
// Linux boxes", 23 Dec 2026): what may go out of a box and what may come back
// in, decided here without touching anything, so that tests can check every
// rule (tests/tst_doorsrules.cpp). zirah-box-doors (boxdoors.cpp) does the
// rest.
//
//   Web links go out      only http and https, never a page of this computer
//                         (localhost); the box's own xdg-open hands them to
//                         zirah-box-doors, which opens them with zirah-open.
//   Sign-ins come back    a link that names a return address on this
//                         computer (redirect_uri=http://localhost:53682/…) opens
//                         that one port to the box for one sign-in; links of
//                         the box apps' own kinds (quillmate://) reach the box
//                         that asked. Never web, mail, file or Zirah's own kinds.
//   Its own keyring       (src/keyring, boxbuses.h)
//
// Everything a box sends is a stranger's: lengths are capped, nothing is
// followed, and what's shown to the person is the scheme and host only.
#include <QByteArray>
#include <QHostAddress>
#include <QList>
#include <QSet>
#include <QString>
#include <QStringList>

namespace lockers::doors
{
// ---- links out -------------------------------------------------------------------

/** A return address on this computer that a link names. */
struct ReturnPort
{
    QString host;    // as the link wrote it: "localhost", "127.0.0.1" or "::1"
    int port = 0;    // 1024 to 65535
};

struct LinkOut
{
    bool ok = false;
    QString why;                 // for the person, when not ok
    QString scheme, host;        // what may be shown and kept ("https", "accounts.example.org")
    ReturnPort port;             // port 0: none
    QStringList schemes;         // box apps' kinds of link it names as where to come back (quillmate)
    QString state;               // OAuth's state=, at most 256: what the sign-in sends back with it
    bool signIn = false;         // looks like a sign-in page (OAuth's parameters, a return address)
};

/** The most a link may be: zirah-open's own limit */
inline constexpr int kMaxUrl = 32 * 1024;

/**
 * Whether a box may open @p url in the person's browser, and what it names.
 * Only return-address parameters (redirect_uri, callback, return_to…) name a
 * port or a kind of link to come back as: a value elsewhere in the link names
 * nothing. @p own as for isThisComputer.
 */
LinkOut checkLinkOut(const QString &url, const QStringList &own = {});

/**
 * A host name or address that is this computer: localhost (and *.localhost),
 * 127.0.0.0/8, ::1, 0.0.0.0, ::, and any of @p own (its network's addresses
 * and names, QNetworkInterface's and the host name: zirah-box-doors passes them).
 */
bool isThisComputer(const QString &host, const QStringList &own = {});

// ---- kinds of link -----------------------------------------------------------------

/**
 * A kind of link a box app may take: a plain scheme name (letters, digits,
 * + . -, starting with a letter, at most 64), and not one of the system's:
 * web, mail, files, network shares, calls, the desktop's own, Zirah's.
 * @p scheme in lower case.
 */
bool boxScheme(const QString &scheme);

/**
 * An app's MimeType line, as a box's desktop entry has it, without the kinds
 * of link (x-scheme-handler/…): the host must never send links to a box by
 * itself. The box apps' own kinds go into @p schemes (lower case, each once).
 */
QString documentTypes(const QString &mimeTypes, QStringList *schemes);

// ---- links coming back -----------------------------------------------------------------

/** One app in a box that takes a kind of link (from Lockers' exported entries). */
struct SchemeApp
{
    QString scheme, box, desktopId, name, exec;
};

/** What a box opened lately, for where a link coming back goes. */
struct Recent
{
    QString box;
    qint64 at = 0;               // ms since 1970
    QStringList schemes;         // the kinds of link it named to come back as
    QStringList states;          // and the states it sent with them (OAuth's state=)
    bool signIn = false;
};

inline constexpr qint64 kRecentMs = 10 * 60 * 1000;

/**
 * The box a link of @p scheme goes to, without asking, only when no other box
 * could be the one: the only box with an app for it, or the one box that sent
 * @p state (the link's own state=) in a sign-in naming that kind of link in
 * the last ten minutes. A box can name any kind of link in a link of its
 * own, so having named it is never enough. "" when the person has to choose:
 * then @p ask lists the boxes that could take it (empty when none can).
 * @p open: boxes whose door for sign-ins is open.
 */
QString chooseBox(const QString &scheme, const QString &state, const QList<SchemeApp> &apps, const QList<Recent> &recent,
                  const QSet<QString> &open, qint64 now, QStringList *ask);

/**
 * An exported box app's Exec line (`zirah-box run BOX PROGRAM … %u`) as the
 * program to start for @p url: the desktop entry rules (quotes, escapes),
 * %u %U %f %F as the link (one argument), %i %c %k left out, %% a %. Empty
 * unless it starts `zirah-box run BOX` for exactly @p box.
 */
QStringList execWithUrl(const QString &exec, const QString &box, const QString &url);

/** What the person may see of a link: its scheme and host (and a path that is only letters), the rest as dots. */
QString shownLink(const QString &url);

// ---- the router entry ---------------------------------------------------------------------

/** The desktop id of "Apps in your Linux boxes", which takes the box apps' kinds of link for them. */
inline const QString kRouterId = QStringLiteral("org.zirah.BoxLinks");

/** The box apps' kinds of link, from the exported entries in @p appsDir (X-Zirah-Box-Schemes). */
QList<SchemeApp> schemeApps(const QString &appsDir);

/** The kinds of link the computer's own apps (not boxes') take, from desktop entries in @p dirs. */
QSet<QString> hostSchemes(const QStringList &dirs);

/** The router's desktop entry for these kinds of link ("" when there are none: then there is no entry). */
QByteArray routerEntry(const QStringList &schemes, const QString &program);

/**
 * Write (or remove) the router entry in @p appsDir for the box apps' kinds of
 * link that no app of the computer's own takes. Returns the kinds it took.
 */
QStringList updateRouter(const QString &appsDir, const QStringList &hostDirs, const QString &program,
                         const QString &mimeapps = QString());

/** Kinds of link (x-scheme-handler/…) that mimeapps.list's [Default Applications] give to another app than the router. */
QSet<QString> defaultsElsewhere(const QByteArray &mimeapps);

/**
 * mimeapps.list with the router listed first under [Added Associations] for
 * exactly these kinds of link (and taken out of the others): browsers find
 * handlers through GIO, which reads no desktop entry's MimeType without a
 * cache or this list. Everything else in the file is kept as it was.
 */
QByteArray routerAssociations(const QByteArray &mimeapps, const QStringList &schemes);

// ---- a return port's gate ----------------------------------------------------------------------
// A return port takes the browser's visit back from a sign-in page, nothing
// else: one GET of a page, rebuilt without the browser's cookies or anything
// of its own, and the box's answer passed back as a plain page that can't run
// scripts, set cookies or send forms (so a box can't reach the person's other
// localhost pages through their browser).
inline constexpr int kGateRequestMost = 16 * 1024;
inline constexpr int kGateReplyHeadMost = 64 * 1024;
inline constexpr int kGateBodyMost = 1024 * 1024;
struct GateVisit
{
    int refuse = 0;         // an HTTP status (400, 403, 405) when it isn't let in
    QByteArray target;      // origin-form: "/callback?code=…"
    QByteArray userAgent;   // the browser's, printable, at most 256
};
/** The browser's request head (up to its blank line) at a return port. */
GateVisit gateVisit(const QByteArray &head);
/** The request that goes into the box for @p visit: HTTP/1.0, Host as the link named it, nothing of the browser's but its name. */
QByteArray gateRequest(const GateVisit &visit, const QString &host, int port);
/**
 * The box app's answer (all of it as it came, at most head + body limits),
 * as the browser gets it: its status, a text or HTML type, a Location only to
 * this same return port or to a web page a box may open (checkLinkOut, @p
 * own), the body (at most 1 MB), and headers that sandbox it. Empty when it
 * isn't an HTTP answer.
 */
QByteArray gateReply(const QByteArray &boxReply, const QString &host, int port, const QStringList &own = {});
/** A page of Zirah's own at a return port (when the box isn't asked or doesn't answer). */
QByteArray gatePage(int status, const QString &text);

// ---- from the kernel's tables --------------------------------------------------------------

/** One line of /proc/net/tcp or tcp6. */
struct TcpEntry
{
    QHostAddress local, remote;
    quint16 localPort = 0, remotePort = 0;
    int state = 0;      // 0x0A: listening, 0x01: established
    uint uid = 0;
    quint64 inode = 0;
};
QList<TcpEntry> parseProcNetTcp(const QByteArray &text);
inline constexpr int kTcpListen = 0x0A;
inline constexpr int kTcpEstablished = 0x01;
}
