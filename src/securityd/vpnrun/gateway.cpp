// SPDX-License-Identifier: GPL-3.0-or-later
#include "gateway.h"

#include "link.h"
#include "names.h"
#include "openconnect.h"

#include <QElapsedTimer>
#include <QHash>
#include <QJsonArray>
#include <QRegularExpression>
#include <QStringList>
#include <QUrl>

#include <arpa/inet.h>
#include <csignal>
#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <dlfcn.h>
#include <list>
#include <utility>
#include <vector>
#include <netdb.h>
#include <poll.h>
#include <sys/random.h>

namespace {

// libopenconnect is opened when it's needed (nothing to build against but
// its own header, openconnect.h, LGPL-2.1)
#define OC_FUNCTIONS(X) \
    X(init_ssl) X(vpninfo_new) X(vpninfo_free) X(set_protocol) X(parse_url) X(set_option_value) X(get_peer_cert_hash) X(set_cafile) \
    X(set_client_cert) X(set_key_password) X(set_reported_os) X(set_loglevel) X(setup_cmd_pipe) X(obtain_cookie) X(set_cookie) X(clear_cookie) \
    X(make_cstp_connection) X(get_ip_info) X(setup_tun_fd) X(setup_dtls) X(mainloop) X(set_setup_tun_handler) X(set_reconnected_handler) \
    X(set_protect_socket_handler) X(override_getaddrinfo) X(set_webview_callback) X(webview_load_changed) X(set_external_browser_callback) \
    X(get_hostname) X(get_dnsname) X(get_port) X(reset_ssl) X(set_system_trust)
struct Library {
#define X(name) decltype(&openconnect_##name) name = nullptr;
    OC_FUNCTIONS(X)
#undef X
    QString load()
    {
        void *h = ::dlopen("libopenconnect.so.5", RTLD_NOW | RTLD_LOCAL);
        if (!h) return QStringLiteral("libopenconnect isn’t on this computer");
#define X(name) \
        name = reinterpret_cast<decltype(name)>(::dlsym(h, "openconnect_" #name)); \
        if (!name) return QStringLiteral("libopenconnect has no openconnect_" #name);
        OC_FUNCTIONS(X)
#undef X
        return {};
    }
} oc;

int s_cancel = -1;                           // libopenconnect's command pipe
volatile sig_atomic_t s_stop = 0;

void onStop(int)
{
    // (once: a second one would cut short the connection it signs out over)
    if (s_stop) return;
    s_stop = 1;
    const char x = OC_CMD_CANCEL;
    if (s_cancel >= 0) { [[maybe_unused]] const ssize_t n = ::write(s_cancel, &x, 1); }
}

// The network under it changed (another Wi-Fi): connect again right away,
// instead of finding out from silence
void onNetwork(int)
{
    const char p = OC_CMD_PAUSE;
    if (s_cancel >= 0) { [[maybe_unused]] const ssize_t n = ::write(s_cancel, &p, 1); }
}

struct Gateway {
    int sock = -1;
    bool running = false, lost = false;      // the tunnel is up; its server went silent
    QJsonObject cfg;
    openconnect_info *vpn = nullptr;
    QString proto, server, serverIp;
    std::list<QJsonObject> waiting;          // came while something else was asked
    QHash<QString, QString> typed;           // fields filled in before (the group, the user name)
    bool web = false;                        // sign in on the gateway's own page
    bool switchToWeb = false;                // the person chose that instead of the form
    int pages = 0;                           // sign-in pages opened since the last time it worked
    oc_form_opt *pageAnswer = nullptr;       // where the page's answer goes in the gateway's form
    bool cancelled = false;
    bool asked = false;                      // a form was answered in this try
    QString lastError, before;               // libopenconnect's own last words; why the try before failed
    QStringList problems;

    bool say(const QJsonObject &o, int fd = -1) const { return vpnlink::send(sock, o, fd); }

    // The next message of one of these kinds; others wait their turn
    QJsonObject next(const QStringList &kinds, int *fd = nullptr)
    {
        for (auto it = waiting.begin(); it != waiting.end(); ++it)
            if (kinds.contains(it->value(QLatin1String("t")).toString())) { const QJsonObject o = *it; waiting.erase(it); return o; }
        while (!s_stop && !cancelled) {
            QJsonObject o;
            int got = -1;
            const int r = vpnlink::receive(sock, &o, &got);
            if (r == 0) { cancelled = true; break; }
            if (r < 0) { if (errno == EINTR) continue; cancelled = true; break; }
            const QString t = o.value(QLatin1String("t")).toString();
            if (t == QLatin1String("cancel")) { if (got >= 0) ::close(got); cancelled = true; break; }
            if (kinds.contains(t)) { if (fd) *fd = got; else if (got >= 0) ::close(got); return o; }
            if (got >= 0) ::close(got);
            waiting.push_back(o);
        }
        return {};
    }

    // A connection of the tunnel's own: marked by the other half, so it
    // goes around the tunnel and through the kill switch
    void mark(int fd) { if (say({{"t", "mark"}}, fd)) next({QStringLiteral("marked")}); }

    // ---- Signing in on the gateway's own page, in the person's browser ----
    //
    // The browser is given an address on this computer, http://127.0.0.1:PORT/
    // ferrix-vpn/TOKEN, which sends it on to the gateway's page. The token tells
    // Ferrix's add-on in the browser which sign-in this is; what to watch for, and
    // on which site (the gateway's only), it's told by Ferrix's security service,
    // never by this address. A browser that was just started may open this address
    // before its add-ons are there: the page waits, and loads itself again, until the
    // add-on has asked (`seen`), or for ten seconds. `done` looks at what came back.
    template<typename Done>
    bool browse(const QString &url, const QStringList &cookies, const QStringList &headers, const QString &host, Done done)
    {
        const int l = ::socket(AF_INET, SOCK_STREAM | SOCK_CLOEXEC | SOCK_NONBLOCK, 0);
        sockaddr_in a{};
        a.sin_family = AF_INET;
        a.sin_addr.s_addr = htonl(INADDR_LOOPBACK);
        socklen_t len = sizeof a;
        if (l < 0 || ::bind(l, reinterpret_cast<sockaddr *>(&a), sizeof a) < 0 || ::listen(l, 4) < 0 || ::getsockname(l, reinterpret_cast<sockaddr *>(&a), &len) < 0) {
            if (l >= 0) ::close(l);
            return false;
        }
        unsigned char raw[16];
        if (::getrandom(raw, sizeof raw, 0) != sizeof raw) { ::close(l); return false; }
        const QByteArray token = QByteArray(reinterpret_cast<char *>(raw), sizeof raw).toHex();
        const QByteArray path = "/ferrix-vpn/" + token;
        say({{"t", "web"}, {"url", QStringLiteral("http://127.0.0.1:%1%2").arg(ntohs(a.sin_port)).arg(QString::fromLatin1(path))},
             // (GlobalProtect's portal and its gateway may each have their own sign-in: a second page isn't a refusal there)
             {"again", pages++ >= (proto == QLatin1String("gp") ? 2 : 1)},
             {"token", QString::fromLatin1(token)}, {"host", host}, {"cookies", QJsonArray::fromStringList(cookies)}, {"headers", QJsonArray::fromStringList(headers)}});
        waiting.remove_if([](const QJsonObject &o) { return o.value(QLatin1String("t")).toString() == QLatin1String("web"); });   // (an earlier sign-in's)
        bool ok = false, seen = false;
        int held = -1;             // a browser that asked, and waits for its answer
        QElapsedTimer asked, first;
        const auto go = [&](bool on) { reply(std::exchange(held, -1), on ? onward(url) : waitPage(host)); };
        while (!s_stop && !cancelled) {
            pollfd p[2] = {{l, POLLIN, 0}, {sock, POLLIN, 0}};
            if (::poll(p, 2, held >= 0 ? 100 : -1) < 0 && errno != EINTR) break;
            if (p[0].revents & POLLIN) {
                const int s = ::accept4(l, nullptr, nullptr, SOCK_CLOEXEC);
                if (s >= 0 && !wants(s, path)) {
                    reply(s, "HTTP/1.1 404 Not Found\r\nContent-Length: 0\r\n" + QByteArray(kPlain) + "\r\n");
                } else if (s >= 0) {
                    if (held >= 0) go(false);
                    held = s;
                    asked.start();
                    if (!first.isValid()) first.start();
                }
            }
            if (held >= 0 && (seen || first.elapsed() > 10000)) go(true);
            else if (held >= 0 && asked.elapsed() > 700) go(false);
            if (p[1].revents) {
                const QJsonObject o = next({QStringLiteral("web")});
                if (o.isEmpty()) continue;
                if (o.value(QLatin1String("seen")).toBool()) { seen = true; continue; }
                const int r = done(o);
                if (r == 0) { ok = true; break; }
                if (r < 0) break;
            }
        }
        if (held >= 0) go(true);
        ::close(l);
        say({{"t", "webdone"}, {"ok", ok}});
        return ok;
    }

    static constexpr char kPlain[] = "Cache-Control: no-store\r\nReferrer-Policy: no-referrer\r\nConnection: close\r\n";

    // Is it the browser, asking for the sign-in's page?
    static bool wants(int s, const QByteArray &path)
    {
        const timeval limit{2, 0};
        ::setsockopt(s, SOL_SOCKET, SO_RCVTIMEO, &limit, sizeof limit);
        ::setsockopt(s, SOL_SOCKET, SO_SNDTIMEO, &limit, sizeof limit);
        QByteArray in;
        char buf[2048];
        while (in.size() < 16384 && !in.contains("\r\n\r\n")) {
            const ssize_t n = ::recv(s, buf, sizeof buf, 0);
            if (n <= 0) break;
            in.append(buf, n);
        }
        return in.startsWith("GET " + path + ' ');
    }

    static void reply(int s, const QByteArray &out)
    {
        for (qsizetype at = 0; at < out.size();) {
            const ssize_t n = ::send(s, out.constData() + at, out.size() - at, MSG_NOSIGNAL);
            if (n <= 0) break;
            at += n;
        }
        ::shutdown(s, SHUT_WR);
        ::close(s);
    }

    static QByteArray page(const QByteArray &body, const QByteArray &more = {})
    {
        return "HTTP/1.1 200 OK\r\nContent-Type: text/html; charset=utf-8\r\nContent-Length: " + QByteArray::number(body.size()) + "\r\n" + kPlain + more + "\r\n" + body;
    }

    // On to the gateway's page
    static QByteArray onward(const QString &url)
    {
        static const QRegularExpression data(QStringLiteral("^data:text/html;base64,"), QRegularExpression::CaseInsensitiveOption);
        // (a page that posts itself on to the sign-in: SAML's POST form)
        if (data.match(url).hasMatch()) return page(QByteArray::fromBase64(url.mid(url.indexOf(u',') + 1).toLatin1()));
        return "HTTP/1.1 302 Found\r\nLocation: " + QUrl(url).toEncoded() + "\r\nContent-Length: 0\r\n" + kPlain + "\r\n";
    }

    // A moment's wait, no words but the address it's going to
    static QByteArray waitPage(const QString &host)
    {
        return page("<!doctype html><meta name=viewport content='width=device-width'><title>" + host.toHtmlEscaped().toUtf8() + "</title>"
                    "<style>:root{color-scheme:light dark}body{margin:0;height:100vh;display:grid;place-content:center;gap:18px;font:500 17px Inter,sans-serif;text-align:center}"
                    "i{height:3px;width:220px;border-radius:2px;background:#8884;overflow:hidden}i:after{content:'';display:block;height:100%;width:40%;border-radius:2px;background:#2563eb;animation:a 1.2s ease-in-out infinite alternate}"
                    "@keyframes a{to{transform:translateX(150%)}}</style><span>" + host.toHtmlEscaped().toUtf8() + "</span><i></i>", "Refresh: 1\r\n");
    }

    // libopenconnect wants a page's address, cookies and headers (GlobalProtect's
    // answers are headers, or the same words in a comment in the page)
    int webview(const char *uri)
    {
        const QUrl u(QString::fromUtf8(uri));
        const bool gp = proto == QLatin1String("gp");
        return browse(QString::fromUtf8(uri), gp ? QStringList() : QStringList{QStringLiteral("acSaml*"), QStringLiteral("webvpn*"), QStringLiteral("sso*")},
                      gp ? QStringList{QStringLiteral("saml-username"), QStringLiteral("prelogin-cookie"), QStringLiteral("portal-userauthcookie"), QStringLiteral("saml-auth-status")}
                         : QStringList(), host(), [this](const QJsonObject &o) {
            QList<QByteArray> keep;
            QJsonObject headers = o.value(QLatin1String("headers")).toObject();
            const QString page = o.value(QLatin1String("page")).toString();
            for (const char *name : {"saml-username", "prelogin-cookie", "portal-userauthcookie"}) {
                static const QString pattern = QStringLiteral("<%1>([^<]{1,8192})</%1>");
                const auto m = QRegularExpression(pattern.arg(QLatin1String(name))).match(page);
                if (m.hasMatch() && !headers.contains(QLatin1String(name))) headers.insert(QLatin1String(name), m.captured(1));
            }
            const QByteArray url = o.value(QLatin1String("url")).toString().toUtf8();
            const auto list = [&keep](const QJsonObject &from) {
                const qsizetype first = keep.size();
                for (auto it = from.begin(); it != from.end(); ++it) keep << it.key().toUtf8() << it.value().toString().toUtf8();
                return std::pair{first, keep.size()};
            };
            // (cookies an earlier sign-in left in the browser don't count: an old "it failed" would end this one)
            QJsonObject fresh = o.value(QLatin1String("cookies")).toObject();
            for (const QJsonValue &old : o.value(QLatin1String("old")).toArray()) fresh.remove(old.toString());
            const auto c = list(fresh), h = list(headers);
            std::vector<const char *> cookies, heads;
            for (qsizetype i = c.first; i < c.second; ++i) cookies.push_back(keep[i].constData());
            for (qsizetype i = h.first; i < h.second; ++i) heads.push_back(keep[i].constData());
            cookies.push_back(nullptr);
            heads.push_back(nullptr);
            oc_webview_result r{url.constData(), cookies.data(), heads.data()};
            const int ret = oc.webview_load_changed(vpn, &r);
            // GlobalProtect's answer goes back under its own name, which
            // libopenconnect 9.12 doesn't do ("passwd", which gateways refuse)
            if (ret == 0 && pageAnswer && !qstrcmp(pageAnswer->name, "passwd")) {
                for (const char *name : {"prelogin-cookie", "portal-userauthcookie"}) {
                    if (!headers.contains(QLatin1String(name))) continue;
                    char *own = ::strdup(name);
                    if (own) std::swap(pageAnswer->name, own);
                    ::free(own);
                    break;
                }
            }
            return ret == 0 ? 0 : ret == -EAGAIN ? 1 : -1;
        }) ? 0 : -EINVAL;
    }

    QString host() const
    {
        const char *n = oc.get_dnsname(vpn);
        return n && *n ? QString::fromUtf8(n) : server;
    }

    // FortiGate, F5, Ivanti and Juniper: after signing in on the gateway's
    // page, its own cookie is the sign-in
    bool signInByCookie()
    {
        const QString h = host();
        const int port = oc.get_port(vpn);
        const QString base = QStringLiteral("https://%1%2").arg(h.contains(u':') ? u'[' + h + u']' : h, port == 443 ? QString() : u':' + QString::number(port));
        const QString path = cfg.value(QLatin1String("path")).toString();
        const QString name = proto == QLatin1String("fortinet") ? QStringLiteral("SVPNCOOKIE") : proto == QLatin1String("f5") ? QStringLiteral("MRHSession") : QStringLiteral("DSID");
        const QString start = proto == QLatin1String("fortinet") ? QStringLiteral("/remote/saml/start") + (path.isEmpty() ? QString() : QStringLiteral("?realm=") + QString::fromLatin1(QUrl::toPercentEncoding(path)))
                                                                 : u'/' + path;
        QStringList names{name};
        if (proto == QLatin1String("f5")) names << QStringLiteral("F5_ST");
        QString cookie;
        const bool ok = browse(base + start, names, {}, h, [&](const QJsonObject &o) {
            const QJsonObject got = o.value(QLatin1String("cookies")).toObject();
            const QString v = got.value(name).toString();
            if (v.isEmpty()) return 1;
            // F5 gives its cookie before the sign-in too: it counts on the pages after it
            const QString at = QUrl(o.value(QLatin1String("url")).toString()).path();
            if (proto == QLatin1String("f5") && !at.startsWith(QLatin1String("/vdesk/"))) return 1;
            // One left in the browser from an earlier sign-in doesn't count, unless
            // the gateway itself has just shown the page behind the sign-in for it
            if (o.value(QLatin1String("old")).toArray().contains(name)
                && !(o.value(QLatin1String("loaded")).toBool() && at.startsWith(proto == QLatin1String("fortinet") ? QLatin1String("/sslvpn/portal") : QLatin1String("/dana/"))) && proto != QLatin1String("f5")) return 1;
            cookie = name + u'=' + v;
            const QString st = got.value(QStringLiteral("F5_ST")).toString();
            if (!st.isEmpty()) cookie += QStringLiteral("; F5_ST=") + st;
            return 0;
        });
        if (!ok) return false;
        oc.set_cookie(vpn, cookie.toUtf8().constData());
        return true;
    }

    // ---- The gateway's form, asked of the person ----
    static bool isUser(const oc_form_opt *f)
    {
        static const QRegularExpression user(QStringLiteral("user|login|^uname$|e-?mail"), QRegularExpression::CaseInsensitiveOption);
        return f->type == OC_FORM_OPT_TEXT && user.match(QString::fromUtf8(f->name)).hasMatch();
    }

    int form(oc_auth_form *f)
    {
        QJsonArray fields;
        QList<oc_form_opt *> shown;
        pageAnswer = nullptr;
        for (oc_form_opt *o = f->opts; o; o = o->next) {
            if (o->type == OC_FORM_OPT_SSO_TOKEN && proto == QLatin1String("gp")) pageAnswer = o;
            if (o->flags & OC_FORM_OPT_IGNORE) continue;
            const QString name = QString::fromUtf8(o->name ? o->name : ""), label = QString::fromUtf8(o->label ? o->label : "").trimmed();
            if (o->type == OC_FORM_OPT_SELECT) {
                auto *s = reinterpret_cast<oc_form_opt_select *>(o);
                const bool group = f->authgroup_opt == s;
                QJsonArray choices;
                QString now;
                for (int i = 0; i < s->nr_choices; ++i) {
                    const QString v = QString::fromUtf8(s->choices[i]->name), l = QString::fromUtf8(s->choices[i]->label ? s->choices[i]->label : s->choices[i]->name);
                    choices << QJsonObject{{"value", v}, {"label", l}};
                    if (group ? i == f->authgroup_selection : i == 0) now = v;
                    if (typed.value(QStringLiteral("group")) == v || typed.value(QStringLiteral("group")) == l) now = v;
                }
                if (s->nr_choices == 0) continue;
                // The group chosen before, or the only one: set without asking.
                // Another group may have another form, so it's asked for again.
                if (group && (s->nr_choices == 1 || typed.contains(QStringLiteral("group")))) {
                    oc.set_option_value(o, now.toUtf8().constData());
                    if (QString::fromUtf8(s->choices[f->authgroup_selection]->name) != now) return OC_FORM_RESULT_NEWGROUP;
                    continue;
                }
                fields << QJsonObject{{"name", name}, {"label", label}, {"type", "select"}, {"group", group}, {"choices", choices}, {"value", now}};
                shown << o;
            } else if (o->type == OC_FORM_OPT_TEXT || o->type == OC_FORM_OPT_PASSWORD) {
                const bool user = isUser(o);
                const bool code = !user && (o->flags & OC_FORM_OPT_NUMERIC || label.contains(QLatin1String("code"), Qt::CaseInsensitive) || label.contains(QLatin1String("token"), Qt::CaseInsensitive));
                fields << QJsonObject{{"name", name}, {"label", label}, {"type", user ? "user" : code ? "code" : o->type == OC_FORM_OPT_TEXT ? "text" : "password"},
                                      {"value", user ? typed.value(QStringLiteral("user")) : QString()}};
                shown << o;
            }
        }
        const auto words = [](const char *s) { return s ? QString::fromUtf8(s).trimmed().left(600) : QString(); };
        if (shown.isEmpty()) {
            if (f->error && *f->error) lastError = words(f->error);
            return OC_FORM_RESULT_OK;
        }
        const bool canWeb = proto != QLatin1String("anyconnect") && proto != QLatin1String("gp");
        say({{"t", "form"}, {"fields", fields}, {"message", words(f->message)}, {"banner", words(f->banner)}, {"error", f->error && *f->error ? words(f->error) : before}, {"web", canWeb}});
        before.clear();
        asked = true;
        const QJsonObject a = next({QStringLiteral("answer")});
        if (a.isEmpty()) { cancelled = true; return OC_FORM_RESULT_CANCELLED; }
        if (a.value(QLatin1String("web")).toBool() && canWeb) { switchToWeb = true; return OC_FORM_RESULT_CANCELLED; }
        const QJsonObject values = a.value(QLatin1String("fields")).toObject();
        bool otherGroup = false;
        for (oc_form_opt *o : shown) {
            const QString v = values.value(QString::fromUtf8(o->name)).toString();
            if (isUser(o)) typed.insert(QStringLiteral("user"), v);
            if (o->type == OC_FORM_OPT_SELECT) {
                auto *s = reinterpret_cast<oc_form_opt_select *>(o);
                bool known = false;
                for (int i = 0; i < s->nr_choices; ++i) known |= v == QString::fromUtf8(s->choices[i]->name);
                if (!known) continue;
                if (f->authgroup_opt == s) {
                    typed.insert(QStringLiteral("group"), v);
                    say({{"t", "keep"}, {"group", v}});
                    otherGroup = v != QString::fromUtf8(s->choices[f->authgroup_selection]->name);
                }
            }
            oc.set_option_value(o, v.toUtf8().constData());
        }
        if (typed.contains(QStringLiteral("user"))) say({{"t", "keep"}, {"user", typed.value(QStringLiteral("user"))}});
        return otherGroup ? OC_FORM_RESULT_NEWGROUP : OC_FORM_RESULT_OK;
    }

    int certificate(const char *reason)
    {
        const QString hash = QString::fromUtf8(oc.get_peer_cert_hash(vpn));
        if (!hash.isEmpty() && hash == cfg.value(QLatin1String("pin")).toString()) return 0;
        say({{"t", "cert"}, {"reason", QString::fromUtf8(reason)}, {"hash", hash}, {"host", host()}});
        const QJsonObject a = next({QStringLiteral("answer")});
        if (!a.value(QLatin1String("trust")).toBool()) { cancelled = true; return -EINVAL; }
        cfg.insert(QStringLiteral("pin"), hash);
        return 0;
    }

    // ---- The tunnel ----
    void tunnelUp()
    {
        const oc_ip_info *ip = nullptr;
        if (oc.get_ip_info(vpn, &ip, nullptr, nullptr) != 0 || !ip) return;
        const auto list = [](const oc_split_include *i) {
            QJsonArray a;
            for (; i && a.size() < 2000; i = i->next) a << QString::fromUtf8(i->route);
            return a;
        };
        QJsonArray dns, domains;
        for (const char *d : ip->dns) if (d) dns << QString::fromUtf8(d);
        for (const QString &d : QString::fromUtf8(ip->domain ? ip->domain : "").split(QRegularExpression(QStringLiteral("[\\s,]+")), Qt::SkipEmptyParts)) domains << d;
        const auto text = [](const char *s) { return QString::fromUtf8(s ? s : ""); };
        say({{"t", "config"}, {"addr", text(ip->addr)}, {"mask", text(ip->netmask)}, {"addr6", text(ip->addr6)}, {"net6", text(ip->netmask6)},
             {"mtu", ip->mtu}, {"dns", dns}, {"domains", domains}, {"split", list(ip->split_dns)}, {"in", list(ip->split_includes)}, {"out", list(ip->split_excludes)}});
        int fd = -1;
        const QJsonObject a = next({QStringLiteral("tun")}, &fd);
        if (fd < 0) { problems << a.value(QLatin1String("why")).toString(); onStop(0); return; }
        oc.setup_tun_fd(vpn, fd);
    }

    QString why(const QString &otherwise) const { return lastError.isEmpty() ? otherwise : lastError; }
    int run();
};

Gateway *s_gateway = nullptr;

// Only its words for people go to the journal (PRG_INFO and worse); cookies
// and passwords are only in its debug output, which is never turned on
void progress(void *, int level, const char *fmt, ...)
{
    char text[1024];
    va_list args;
    va_start(args, fmt);
    std::vsnprintf(text, sizeof text, fmt, args);
    va_end(args);
    if (level > PRG_INFO) return;
    const QString line = QString::fromUtf8(text).trimmed();
    if (line.isEmpty()) return;
    if (level == PRG_ERR) s_gateway->lastError = line.left(300);
    // It tries again by itself, without telling anyone but the log
    if (s_gateway->running && !s_gateway->lost && line.startsWith(QLatin1String("Failed to reconnect"))) {
        s_gateway->lost = true;
        s_gateway->say({{"t", "state"}, {"state", "trying"}});
    }
    std::fprintf(stderr, "%s\n", line.toUtf8().constData());
}

int Gateway::run()
{
    const QString missing = oc.load();
    if (!missing.isEmpty()) { say({{"t", "end"}, {"why", missing}}); return 1; }
    cfg = next({QStringLiteral("start")});
    if (cfg.isEmpty()) return 1;
    proto = cfg.value(QLatin1String("proto")).toString();
    server = cfg.value(QLatin1String("server")).toString();
    serverIp = cfg.value(QLatin1String("ip")).toString();
    // (AnyConnect and GlobalProtect say themselves which page to open, when there's one)
    web = cfg.value(QLatin1String("web")).toBool() && proto != QLatin1String("anyconnect") && proto != QLatin1String("gp");
    for (const char *k : {"user", "group"})
        if (!cfg.value(QLatin1String(k)).toString().isEmpty()) typed.insert(QLatin1String(k), cfg.value(QLatin1String(k)).toString());

    oc.init_ssl();
    vpn = oc.vpninfo_new("Open AnyConnect VPN Agent v9.12",
                         [](void *p, const char *reason) { return static_cast<Gateway *>(p)->certificate(reason); }, nullptr,
                         [](void *p, oc_auth_form *f) { return static_cast<Gateway *>(p)->form(f); }, progress, this);
    if (!vpn) { say({{"t", "end"}, {"why", "libopenconnect didn’t start"}}); return 1; }
    oc.set_loglevel(vpn, PRG_INFO);
    s_cancel = oc.setup_cmd_pipe(vpn);
    oc.set_protocol(vpn, proto.toLatin1().constData());
    oc.set_reported_os(vpn, "linux-64");
    const int port = cfg.value(QLatin1String("port")).toInt();
    const QString path = proto == QLatin1String("fortinet") && web ? QString() : cfg.value(QLatin1String("path")).toString();
    const QByteArray url = QStringLiteral("https://%1%2/%3").arg(server.contains(u':') ? u'[' + server + u']' : server, port > 0 && port != 443 ? u':' + QString::number(port) : QString(), path).toUtf8();
    if (oc.parse_url(vpn, url.constData()) != 0) { say({{"t", "end"}, {"why", "That isn’t a gateway’s address"}}); return 1; }
    const QByteArray ca = cfg.value(QLatin1String("ca")).toString().toUtf8(), cert = cfg.value(QLatin1String("cert")).toString().toUtf8(),
                     certPass = cfg.value(QLatin1String("certPass")).toString().toUtf8();
    if (!ca.isEmpty()) oc.set_cafile(vpn, ca.constData());
    if (!cert.isEmpty()) {
        oc.set_client_cert(vpn, cert.constData(), cert.constData());
        oc.set_key_password(vpn, certPass.constData());
    }
    oc.set_protect_socket_handler(vpn, [](void *p, int fd) { static_cast<Gateway *>(p)->mark(fd); });
    // The server's address was looked up already; another name it sends us to
    // is asked of the network's names server with a marked packet (names.h)
    oc.override_getaddrinfo(vpn, [](void *p, const char *node, const char *service, const addrinfo *hints, addrinfo **res) {
        auto *g = static_cast<Gateway *>(p);
        const QString name = QString::fromUtf8(node ? node : "");
        QString ip = name.compare(g->server, Qt::CaseInsensitive) == 0 ? g->serverIp : QString();
        if (ip.isEmpty()) ip = vpnnames::lookUp(name, [g](int fd) { g->mark(fd); });
        return ::getaddrinfo(ip.isEmpty() ? node : ip.toLatin1().constData(), service, hints, res);
    });
    oc.set_webview_callback(vpn, [](openconnect_info *, const char *uri, void *p) { return static_cast<Gateway *>(p)->webview(uri); });
    // Cisco's other way: the browser ends on a page of libopenconnect's own
    oc.set_external_browser_callback(vpn, [](openconnect_info *, const char *uri, void *p) {
        auto *g = static_cast<Gateway *>(p);
        g->say({{"t", "web"}, {"url", QString::fromUtf8(uri)}, {"host", g->host()}});
        return 0;
    });
    oc.set_setup_tun_handler(vpn, [](void *p) { static_cast<Gateway *>(p)->tunnelUp(); });
    oc.set_reconnected_handler(vpn, [](void *p) {
        static_cast<Gateway *>(p)->lost = false;
        static_cast<Gateway *>(p)->pages = 0;
        static_cast<Gateway *>(p)->say({{"t", "state"}, {"state", "on"}});
    });

    QString end;
    int refused = 0;
    while (!s_stop && !cancelled) {
        lastError.clear();
        asked = false;
        say({{"t", "state"}, {"state", "connecting"}});
        if (web) {
            if (!signInByCookie()) { end = s_stop || cancelled ? QString() : why(QStringLiteral("The sign-in didn’t finish")); break; }
        } else {
            const int r = oc.obtain_cookie(vpn);
            say({{"t", "webdone"}, {"ok", r == 0}});
            if (switchToWeb) { switchToWeb = false; web = true; say({{"t", "keep"}, {"web", true}}); continue; }
            if (r != 0) {
                if (s_stop || cancelled) break;
                // The wrong password too many times ends it on some gateways: once more from the start
                if (r > 0 || !asked || ++refused > 2) { end = why(QStringLiteral("The gateway didn’t accept the sign-in")); break; }
                before = why(QStringLiteral("The gateway didn’t accept the sign-in"));
                oc.reset_ssl(vpn);
                continue;
            }
        }
        refused = 0;
        if (oc.make_cstp_connection(vpn) != 0) {
            if (!s_stop && !cancelled) end = why(QStringLiteral("The gateway didn’t start the tunnel"));
            break;
        }
        oc.setup_dtls(vpn, 60);
        int r = 0;
        running = true;
        while (!s_stop && !cancelled) {
            // A day of trying when the network goes (after 4 seconds, 8, 12…): the VPN
            // stays "trying", and what it covers stays held
            r = oc.mainloop(vpn, 86400, 4);
            if (r) break;
        }
        running = lost = false;
        if (!problems.isEmpty()) { end = problems.first(); break; }
        if (s_stop || cancelled) break;
        // Signed out by the gateway (the time ran out): sign in again
        oc.clear_cookie(vpn);
        oc.reset_ssl(vpn);
        if (r != -EPERM && r != -EPIPE) { end = why(QStringLiteral("The gateway ended the VPN")); break; }
        say({{"t", "state"}, {"state", "again"}});
    }
    if (vpn) oc.vpninfo_free(vpn);
    say({{"t", "end"}, {"why", end}, {"cancelled", cancelled}});
    return 0;
}

}   // namespace

int runGateway(int sock)
{
    struct sigaction sa{};
    sa.sa_handler = onStop;
    ::sigaction(SIGTERM, &sa, nullptr);
    ::sigaction(SIGINT, &sa, nullptr);
    sa.sa_handler = onNetwork;
    ::sigaction(SIGUSR1, &sa, nullptr);
    ::signal(SIGPIPE, SIG_IGN);
    Gateway g;
    g.sock = sock;
    s_gateway = &g;
    return g.run();
}
