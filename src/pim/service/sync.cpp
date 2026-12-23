// zirah-pim: keeping calendars and address books in step with the person's
// accounts: CalDAV/CardDAV (iCloud, Fastmail, Nextcloud, Google with a
// sign-in token, any server), Microsoft Graph, and web calendars by link.
// Changes made here go first (with If-Match, so a newer copy on the server is
// never overwritten: the server's copy wins and comes back), then what
// changed on the server comes in.
#include "service.h"

#include "accountsfile.h"
#include "oauth.h"
#include "secrets.h"
#include "signin.h"
#include "vcard.h"

#include <QCryptographicHash>
#include <QDateTime>
#include <QPointer>

#include <thread>

namespace
{
const char *const kPalette[] = {"#2563EB", "#7C3AED", "#16A34A", "#DB2777", "#0891B2", "#D97706", "#DC2626", "#4F46E5", "#0D9488", "#65A30D"};
qint64 nowSecs() { return QDateTime::currentSecsSinceEpoch(); }
bool isDavKind(const QString &k) { return k == "google" || k == "icloud" || k == "fastmail" || k == "nextcloud" || k == "caldav"; }
}

QString PimService::collectionId(const QString &account, const QString &url) const
{
    return account + ':' + QString::fromLatin1(QCryptographicHash::hash(url.toUtf8(), QCryptographicHash::Sha1).toHex().left(12));
}

QString PimService::nextColor() const
{
    QSet<QString> used;
    for (const pim::Collection &c : m_store.collections("calendar")) used.insert(c.color.toUpper());
    for (const char *c : kPalette)
        if (!used.contains(QString::fromLatin1(c).toUpper())) return QString::fromLatin1(c);
    return QString::fromLatin1(kPalette[used.size() % (sizeof kPalette / sizeof *kPalette)]);
}

pim::DavConfig PimService::davConfig(const QJsonObject &a, const QByteArray &password, const QString &token) const
{
    const QJsonObject dav = a.value("dav").toObject();
    const QString kind = a.value("kind").toString();
    pim::DavConfig c;
    c.account = a.value("id").toString();
    const QString server = dav.value("server").toString();
    c.calendars = dav.value("calendars").toString().isEmpty() ? pim::Dav::startUrl("calendar", kind, server, a.value("email").toString())
                                                             : QUrl(dav.value("calendars").toString());
    c.contacts = dav.value("contacts").toString().isEmpty() ? pim::Dav::startUrl("contacts", kind, server, a.value("email").toString())
                                                           : QUrl(dav.value("contacts").toString());
    c.username = dav.value("username").toString(a.value("email").toString());
    c.password = password;
    c.bearer = token;
    c.pin = dav.value("pin").toString();
    return c;
}

// ---- secrets and sign-in tokens ---------------------------------------------------------------------

void PimService::withSecret(const QString &id, const QString &key, std::function<void(const QByteArray &)> then)
{
    if (key == "password" && !m_states[id].password.isEmpty()) {
        then(m_states[id].password);
        return;
    }
    auto self = QPointer<PimService>(this);
    std::thread([self, id, key, then] {
        const QByteArray secret = mail::SecretStore::instance().read(id, key);
        QMetaObject::invokeMethod(self, [self, id, key, secret, then] {
            if (!self) return;
            if (key == "password" && self->m_states.contains(id)) self->m_states[id].password = secret;
            then(secret);
        }, Qt::QueuedConnection);
    }).detach();
}

void PimService::withToken(const QString &id, std::function<void(const QString &, const QString &)> then)
{
    State &s = m_states[id];
    if (!s.accessToken.isEmpty() && s.tokenUntil > nowSecs() + 60) {
        then(s.accessToken, {});
        return;
    }
    const QJsonObject a = account(id);
    const QString kind = a.value("kind").toString();
    // Ask only for what the account has on: Microsoft refuses a renewal that
    // asks for more than was agreed to (Calendar alone, say)
    QStringList parts;
    if (a.value("calendar").toObject().value("on").toBool()) parts << QStringLiteral("calendar");
    if (a.value("contacts").toObject().value("on").toBool()) parts << QStringLiteral("contacts");
    if (parts.isEmpty()) parts = {QStringLiteral("calendar"), QStringLiteral("contacts")};
    const mail::OAuthClient client = pim::signInClient(kind, parts);
    if (!client.configured()) {
        then({}, pim::notRegisteredWords(kind));
        return;
    }
    auto self = QPointer<PimService>(this);
    std::thread([self, id, client, then] {
        const QByteArray refresh = mail::SecretStore::instance().read(id, "refresh_token");
        mail::Tokens t;
        if (refresh.isEmpty()) {
            t.error = QObject::tr("Sign in again: Zirah has no sign-in for this account.");
            t.signInAgain = true;
        } else t = mail::refreshTokens(client, QString::fromUtf8(refresh));
        QMetaObject::invokeMethod(self, [self, id, t, then] {
            if (!self) return;
            if (!t.access.isEmpty()) {
                State &st = self->m_states[id];
                st.accessToken = t.access;
                st.tokenUntil = t.expiresAt;
                then(t.access, {});
            } else then({}, t.error.isEmpty() ? QObject::tr("Signing in didn’t work. Sign in again.") : t.error);
        }, Qt::QueuedConnection);
    }).detach();
}

// ---- the round --------------------------------------------------------------------------------------

void PimService::syncAll(bool force)
{
    for (const QJsonValue &v : m_accounts) {
        const QJsonObject a = v.toObject();
        const QString kind = a.value("kind").toString();
        if (kind == "mail" || kind.isEmpty()) continue;
        const bool on = a.value("calendar").toObject().value("on").toBool() || a.value("contacts").toObject().value("on").toBool();
        if (!on) continue;
        syncAccount(a.value("id").toString(), force);
    }
}

void PimService::syncAccount(const QString &id, bool force)
{
    const QJsonObject a = account(id);
    if (a.isEmpty()) return;
    State &s = m_states[id];
    if (s.syncing) {
        s.again = true;
        return;
    }
    const QString kind = a.value("kind").toString();
    const bool cal = a.value("calendar").toObject().value("on").toBool(), book = a.value("contacts").toObject().value("on").toBool();
    if (kind == "mail" || (!cal && !book)) return;
    if (qEnvironmentVariableIsSet("ZIRAH_PIM_NOSYNC")) {
        // Pictures and tests: nothing leaves; the account looks as if it synced two minutes ago
        s.status = a.value("demoStatus").toString("ok");
        s.problem = a.value("demoProblem").toString();
        s.synced = nowSecs() - 120;
        return;
    }
    // Web calendars are fetched twice a day unless asked
    if (kind == "webcal" && !force && s.synced > nowSecs() - 12 * 3600) return;
    s.syncing = true;
    s.problem.clear();
    changed("accounts");
    if (kind == "webcal") {
        syncWebcal(id, a);
    } else if (kind == "microsoft") {
        withToken(id, [this, id](const QString &token, const QString &error) {
            if (token.isEmpty()) {
                finishSync(id, error, true);
                return;
            }
            const QJsonObject acc = account(id);
            State &st = m_states[id];
            if (!st.graph) {
                st.graph = std::make_shared<pim::Graph>(&m_nam, id);
                connect(st.graph.get(), &pim::Graph::traffic, this, [this](const QString &acc, qint64 n) { m_store.addTraffic(acc, n); });
            }
            st.graph->setToken(token);
            syncGraph(id, acc);
        });
    } else if (kind == "google") {
        withToken(id, [this, id, force](const QString &token, const QString &error) {
            if (token.isEmpty()) {
                finishSync(id, error, true);
                return;
            }
            const QJsonObject acc = account(id);
            State &st = m_states[id];
            const pim::DavConfig cfg = davConfig(acc, {}, token);
            if (!st.dav) {
                st.dav = std::make_shared<pim::Dav>(&m_nam, cfg);
                connect(st.dav.get(), &pim::Dav::traffic, this, [this](const QString &acc, qint64 n) { m_store.addTraffic(acc, n); });
            } else st.dav->config() = cfg;
            syncDav(id, acc, force);
        });
    } else if (isDavKind(kind)) {
        withSecret(id, "password", [this, id, force](const QByteArray &password) {
            const QJsonObject acc = account(id);
            if (acc.isEmpty()) { finishSync(id, {}, false); return; }
            if (password.isEmpty()) {
                finishSync(id, tr("The password isn’t in your keyring (is it locked?). Type it again."), true);
                return;
            }
            State &st = m_states[id];
            const pim::DavConfig cfg = davConfig(acc, password, {});
            if (!st.dav) {
                st.dav = std::make_shared<pim::Dav>(&m_nam, cfg);
                connect(st.dav.get(), &pim::Dav::traffic, this, [this](const QString &acc, qint64 n) { m_store.addTraffic(acc, n); });
            } else st.dav->config() = cfg;
            syncDav(id, acc, force);
        });
    } else {
        finishSync(id, {}, false);
    }
}

void PimService::finishSync(const QString &id, const QString &problem, bool needsYou)
{
    if (!m_states.contains(id)) return;
    State &s = m_states[id];
    s.syncing = false;
    s.problem = problem;
    s.status = problem.isEmpty() ? QStringLiteral("ok") : needsYou ? QStringLiteral("needs") : QStringLiteral("error");
    if (problem.isEmpty()) s.synced = nowSecs();
    if (needsYou) {
        // A password that stopped working is read again next time
        s.password.clear();
        s.accessToken.clear();
    }
    changed("accounts");
    if (s.again) {
        s.again = false;
        QTimer::singleShot(200, this, [this, id] { syncAccount(id, false); });
    }
}

// ---- CalDAV and CardDAV -------------------------------------------------------------------------------

void PimService::syncDav(const QString &id, const QJsonObject &a, bool force)
{
    State &s = m_states[id];
    QList<pim::Collection> mine;
    for (const pim::Collection &c : m_store.collections())
        if (c.account == id) mine << c;
    const bool rediscover = mine.isEmpty() || s.discovered < nowSecs() - 24 * 3600 || (force && s.discovered < nowSecs() - 600);
    if (!rediscover) {
        syncDavCollections(id, mine);
        return;
    }
    const bool cal = a.value("calendar").toObject().value("on").toBool(), book = a.value("contacts").toObject().value("on").toBool();
    s.dav->discover(cal && book ? QString() : cal ? QStringLiteral("calendar") : QStringLiteral("contacts"), [this, id](const pim::DavFound &f) {
        if (!m_states.contains(id)) return;
        State &st = m_states[id];
        if (!f.ok) {
            const bool needs = f.error.contains("401") || !f.certificate.isEmpty() || f.error.contains(tr("password"), Qt::CaseInsensitive);
            finishSync(id, !f.certificate.isEmpty() ? tr("The server’s certificate changed. Check it in Accounts before syncing again.") : f.error, needs);
            return;
        }
        st.discovered = nowSecs();
        const QJsonObject acc = account(id);
        const QJsonObject dav = acc.value("dav").toObject();
        QStringList skip;
        for (const QJsonValue &v : dav.value("skip").toArray()) skip << v.toString();
        const bool cal = acc.value("calendar").toObject().value("on").toBool(), book = acc.value("contacts").toObject().value("on").toBool();
        QSet<QString> seen;
        for (const pim::DavCollection &d : f.collections) {
            if (d.kind == "calendar" && (!cal || !d.events)) continue;
            if (d.kind == "contacts" && !book) continue;
            if (skip.contains(d.url.toString())) continue;
            const QString cid = collectionId(id, d.url.toString());
            seen.insert(cid);
            auto old = m_store.collection(cid);
            pim::Collection c = old ? *old : pim::Collection{};
            c.id = cid;
            c.account = id;
            c.kind = d.kind;
            c.source = "dav";
            c.url = d.url.toString();
            if (!m_userColors.contains(cid) && (!old || old->color.isEmpty()))
                c.color = d.color.isEmpty() ? (d.kind == "contacts" ? QStringLiteral("#64748B") : nextColor()) : d.color;
            c.name = d.name.isEmpty() ? (d.kind == "contacts" ? tr("Contacts") : tr("Calendar")) : d.name;
            c.description = d.description;
            c.readOnly = d.readOnly;
            if (!old) { c.sort = 10; c.enabled = true; }
            m_store.putCollection(c);
        }
        for (const pim::Collection &c : m_store.collections())
            if (c.account == id && !seen.contains(c.id)) m_store.removeCollection(c.id);
        // What discovery learnt, for next time (home sets; the server's own scheduling; my address there)
        const QString calHome = f.calendarHome.toString(), bookHome = f.contactsHome.toString();
        if (dav.value("calendars").toString() != calHome || dav.value("contacts").toString() != bookHome
            || dav.value("scheduling").toBool() != f.scheduling || dav.value("principalEmail").toString() != f.principalEmail) {
            pim::changeAccounts([&](QJsonArray &list) {
                for (int i = 0; i < list.size(); ++i) {
                    QJsonObject x = list[i].toObject();
                    if (x.value("id").toString() != id) continue;
                    QJsonObject d = x.value("dav").toObject();
                    if (!calHome.isEmpty()) d["calendars"] = calHome;
                    if (!bookHome.isEmpty()) d["contacts"] = bookHome;
                    d["scheduling"] = f.scheduling;
                    if (!f.principalEmail.isEmpty()) d["principalEmail"] = f.principalEmail;
                    x["dav"] = d;
                    list[i] = x;
                    return true;
                }
                return false;
            });
            m_accounts = pim::readAccounts();
        }
        changed("calendars");
        QList<pim::Collection> list;
        for (const pim::Collection &c : m_store.collections())
            if (c.account == id) list << c;
        syncDavCollections(id, list);
    });
}

void PimService::syncDavCollections(const QString &id, QList<pim::Collection> list)
{
    if (list.isEmpty()) {
        finishSync(id, {}, false);
        return;
    }
    const pim::Collection c = list.takeFirst();
    syncDavOne(id, c, [this, id, list](const QString &problem) {
        if (!problem.isEmpty()) {
            finishSync(id, problem, problem.contains("401"));
            return;
        }
        syncDavCollections(id, list);
    });
}

void PimService::syncDavOne(const QString &id, const pim::Collection &c, std::function<void(const QString &)> done)
{
    pushDirty(id, c, [this, id, c, done](const QString &problem) {
        if (!problem.isEmpty()) { done(problem); return; }
        if (!m_states.contains(id) || !m_states[id].dav) { done({}); return; }
        QHash<QString, QString> known;
        if (c.kind == "calendar") {
            for (const pim::EventRow &e : m_store.events(c.id, true))
                if (!e.href.isEmpty()) known.insert(e.href, e.dirty ? QString() : e.etag);
        } else {
            for (const pim::CardRow &r : m_store.cardsIn(c.id, true))
                if (!r.href.isEmpty()) known.insert(r.href, r.dirty ? QString() : r.etag);
        }
        m_states[id].dav->sync(QUrl(c.url), c.kind, c.syncToken, known, [this, id, cid = c.id, done](const pim::DavSync &s) {
            auto col = m_store.collection(cid);
            if (!col) { done({}); return; }
            if (!s.ok) {
                done(s.error.isEmpty() ? tr("The server didn’t answer (%1).").arg(s.status) : s.error);
                return;
            }
            storeItems(*col, s);
            pim::Collection updated = *col;
            if (!s.syncToken.isEmpty()) updated.syncToken = s.syncToken;
            if (!s.ctag.isEmpty()) updated.ctag = s.ctag;
            updated.synced = nowSecs();
            m_store.putCollection(updated);
            done({});
        });
    });
}

void PimService::storeItems(const pim::Collection &c, const pim::DavSync &s)
{
    if (s.changed.isEmpty() && s.removed.isEmpty()) return;
    m_store.begin();
    if (c.kind == "calendar") {
        for (const pim::DavItem &it : s.changed) {
            if (it.data.size() > 2 * 1024 * 1024) continue;
            auto old = m_store.eventByHref(c.id, it.href);
            if (old && old->dirty) continue;   // a change made here waits to be sent
            pim::EventRow e;
            e.collection = c.id;
            e.href = it.href;
            e.etag = it.etag;
            e.ics = it.data;
            e.uid = pim::ical::uidOf(it.data);
            if (e.uid.isEmpty()) continue;
            if (old && old->uid != e.uid) m_store.removeEvent(c.id, old->uid);
            m_store.putEvent(e);
        }
        for (const QString &href : s.removed)
            if (auto old = m_store.eventByHref(c.id, href); old && old->dirty != 1) m_store.removeEvent(c.id, old->uid);
    } else {
        for (const pim::DavItem &it : s.changed) {
            if (it.data.size() > 4 * 1024 * 1024) continue;
            auto old = m_store.cardByHref(c.id, it.href);
            if (old && old->dirty) continue;
            pim::CardRow r;
            r.collection = c.id;
            r.href = it.href;
            r.etag = it.etag;
            r.vcf = it.data;
            r.uid = pim::vcard::uidOf(it.data);
            if (r.uid.isEmpty()) r.uid = QString::fromLatin1(QCryptographicHash::hash(it.href.toUtf8(), QCryptographicHash::Sha1).toHex().left(24));
            if (old) r.favourite = old->favourite;
            if (old && old->uid != r.uid) m_store.removeCard(c.id, old->uid);
            m_store.putCard(r, safePhoto(pim::vcard::photoOf(it.data)));
        }
        for (const QString &href : s.removed)
            if (auto old = m_store.cardByHref(c.id, href); old && old->dirty != 1) m_store.removeCard(c.id, old->uid);
    }
    m_store.commit();
    if (c.kind == "calendar") {
        changed("events");
        scheduleReminders();
    } else changed("contacts");
}

void PimService::pushDirty(const QString &id, const pim::Collection &c, std::function<void(const QString &)> done)
{
    struct Item { QString uid, href, etag; QByteArray data; int dirty; };
    QList<Item> items;
    if (c.kind == "calendar") {
        for (const pim::EventRow &e : m_store.dirtyEvents(c.id)) items << Item{e.uid, e.href, e.etag, e.ics, e.dirty};
    } else {
        for (const pim::CardRow &r : m_store.dirtyCards(c.id)) items << Item{r.uid, r.href, r.etag, r.vcf, r.dirty};
    }
    if (items.isEmpty()) { done({}); return; }
    if (c.readOnly) {
        // Nothing can be sent there: the server's copy comes back on this round
        for (const Item &it : items) {
            if (c.kind == "calendar") {
                if (auto e = m_store.event(c.id, it.uid)) { e->dirty = 0; e->etag.clear(); if (e->href.isEmpty()) m_store.removeEvent(c.id, it.uid); else m_store.putEvent(*e); }
            } else if (auto r = m_store.card(c.id, it.uid)) { r->dirty = 0; r->etag.clear(); if (r->href.isEmpty()) m_store.removeCard(c.id, it.uid); else m_store.putCard(*r, m_store.photo(it.uid)); }
        }
        done({});
        return;
    }
    auto next = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weakNext = next;   // the pending callbacks hold it; the function itself doesn't
    *next = [this, id, c, items, done, weakNext](int i) {
        auto next = weakNext.lock();
        if (!next) return;
        if (i >= items.size() || !m_states.contains(id) || !m_states[id].dav) {
            done({});
            return;
        }
        const Item it = items.at(i);
        pim::Dav *dav = m_states[id].dav.get();
        const QUrl url(c.url);
        auto settle = [this, c, it](bool gone, const QString &href, const QString &etag) {
            if (c.kind == "calendar") {
                if (gone) { m_store.removeEvent(c.id, it.uid); return; }
                if (auto e = m_store.event(c.id, it.uid)) {
                    e->dirty = 0;
                    e->href = href;
                    e->etag = etag;
                    m_store.putEvent(*e);
                }
            } else {
                if (gone) { m_store.removeCard(c.id, it.uid); return; }
                if (auto r = m_store.card(c.id, it.uid)) {
                    r->dirty = 0;
                    r->href = href;
                    r->etag = etag;
                    m_store.putCard(*r, m_store.photo(it.uid));
                }
            }
        };
        if (it.dirty == 2) {
            if (it.href.isEmpty()) { settle(true, {}, {}); (*next)(i + 1); return; }
            dav->remove(url, it.href, it.etag, [this, it, settle, next, i, done](const pim::DavPut &p) {
                if (p.ok || p.status == 404 || p.status == 410) settle(true, {}, {});
                else if (p.status == 412) settle(false, it.href, {});   // changed there meanwhile: theirs comes back
                else { done(p.error.isEmpty() ? tr("The server refused a change (%1).").arg(p.status) : p.error); return; }
                (*next)(i + 1);
            });
            return;
        }
        const QString href = it.href.isEmpty() ? pim::Dav::newHref(url, it.uid, c.kind) : it.href;
        dav->put(url, href, it.href.isEmpty() ? QString() : it.etag, it.data, c.kind, [this, it, href, settle, next, i, done](const pim::DavPut &p) {
            if (p.ok) settle(false, p.href.isEmpty() ? href : p.href, p.etag);
            else if (p.status == 412) settle(false, href, {});   // the server's newer copy wins and comes back
            else { done(p.error.isEmpty() ? tr("The server refused a change (%1).").arg(p.status) : p.error); return; }
            (*next)(i + 1);
        });
    };
    (*next)(0);
}

// ---- Microsoft Graph -------------------------------------------------------------------------------------

void PimService::syncGraph(const QString &id, const QJsonObject &a)
{
    State &s = m_states[id];
    pim::Graph *g = s.graph.get();
    const bool cal = a.value("calendar").toObject().value("on").toBool(), book = a.value("contacts").toObject().value("on").toBool();
    // Changes made here first, one at a time
    struct Item { QString collection, calendarId, uid, href; QByteArray data; int dirty; bool card; };
    QList<Item> items;
    for (const pim::Collection &c : m_store.collections()) {
        if (c.account != id) continue;
        if (c.kind == "calendar")
            for (const pim::EventRow &e : m_store.dirtyEvents(c.id)) items << Item{c.id, c.url, e.uid, e.href, e.ics, e.dirty, false};
        else
            for (const pim::CardRow &r : m_store.dirtyCards(c.id)) items << Item{c.id, c.url, r.uid, r.href, r.vcf, r.dirty, true};
    }
    auto self = QPointer<PimService>(this);
    auto after = [self, id, g, cal, book]() {
        if (!self) return;
        // Then everything as Microsoft has it (Graph's lists are small enough to take whole)
        auto pending = std::make_shared<int>(0);
        auto problem = std::make_shared<QString>();
        auto finished = [self, id, pending, problem]() {
            if (!self || --*pending > 0) return;
            self->finishSync(id, *problem, problem->contains("401") || problem->contains(QObject::tr("Sign in")));
        };
        ++*pending;
        if (cal) {
            ++*pending;
            g->calendars([self, id, g, pending, problem, finished](const QJsonArray &list, const QString &error) {
                if (!self) return;
                if (!error.isEmpty()) { *problem = error; finished(); return; }
                QSet<QString> seen;
                for (const QJsonValue &v : list) {
                    const QJsonObject c = v.toObject();
                    const QString cid = self->collectionId(id, c.value("id").toString());
                    seen.insert(cid);
                    auto old = self->m_store.collection(cid);
                    pim::Collection col = old ? *old : pim::Collection{};
                    col.id = cid; col.account = id; col.kind = "calendar"; col.source = "graph"; col.url = c.value("id").toString();
                    col.name = c.value("name").toString();
                    col.readOnly = c.value("readOnly").toBool();
                    if (!old) { col.color = c.value("color").toString().isEmpty() ? self->nextColor() : c.value("color").toString(); col.sort = c.value("isDefault").toBool() ? 5 : 10; }
                    self->m_store.putCollection(col);
                    ++*pending;
                    g->events(col.url, [self, cid, problem, finished](const QList<pim::GraphItem> &items, const QString &error) {
                        if (!self) return;
                        if (!error.isEmpty()) { *problem = error; finished(); return; }
                        QSet<QString> here;
                        self->m_store.begin();
                        for (const pim::GraphItem &it : items) {
                            here.insert(it.id);
                            auto old = self->m_store.eventByHref(cid, it.id);
                            if (old && old->dirty) continue;
                            if (old && old->etag == it.changeKey) continue;
                            pim::EventRow e;
                            e.collection = cid; e.href = it.id; e.etag = it.changeKey; e.ics = it.text; e.uid = pim::ical::uidOf(it.text);
                            if (e.uid.isEmpty()) continue;
                            self->m_store.putEvent(e);
                        }
                        for (const pim::EventRow &e : self->m_store.events(cid, true))
                            if (!e.dirty && !e.href.isEmpty() && !here.contains(e.href)) self->m_store.removeEvent(cid, e.uid);
                        self->m_store.commit();
                        self->changed("events");
                        self->scheduleReminders();
                        finished();
                    });
                }
                for (const pim::Collection &c : self->m_store.collections("calendar"))
                    if (c.account == id && !seen.contains(c.id)) self->m_store.removeCollection(c.id);
                self->changed("calendars");
                finished();
            });
        }
        if (book) {
            ++*pending;
            g->contacts([self, id, problem, finished](const QList<pim::GraphItem> &items, const QString &error) {
                if (!self) return;
                if (!error.isEmpty()) { *problem = error; finished(); return; }
                const QString cid = id + QStringLiteral(":contacts");
                if (!self->m_store.collection(cid)) {
                    pim::Collection col{cid, id, "contacts", "graph", "contacts", QObject::tr("Contacts"), "#64748B"};
                    col.sort = 10;
                    self->m_store.putCollection(col);
                }
                QSet<QString> here;
                self->m_store.begin();
                for (const pim::GraphItem &it : items) {
                    here.insert(it.id);
                    auto old = self->m_store.cardByHref(cid, it.id);
                    if (old && (old->dirty || old->etag == it.changeKey)) continue;
                    pim::CardRow r;
                    r.collection = cid; r.href = it.id; r.etag = it.changeKey; r.vcf = it.text; r.uid = pim::vcard::uidOf(it.text);
                    if (r.uid.isEmpty()) r.uid = it.id.right(40);
                    if (old) r.favourite = old->favourite;
                    self->m_store.putCard(r, {});
                }
                for (const pim::CardRow &r : self->m_store.cardsIn(cid, true))
                    if (!r.dirty && !r.href.isEmpty() && !here.contains(r.href)) self->m_store.removeCard(cid, r.uid);
                self->m_store.commit();
                self->changed("contacts");
                finished();
            });
        }
        finished();
    };
    auto next = std::make_shared<std::function<void(int)>>();
    std::weak_ptr<std::function<void(int)>> weakNext = next;   // the pending callbacks hold it; the function itself doesn't
    *next = [self, g, items, after, weakNext](int i) {
        auto next = weakNext.lock();
        if (!next) return;
        if (!self) return;
        if (i >= items.size()) { after(); return; }
        const Item it = items.at(i);
        auto settle = [self, it, next, i](const QString &newId, const QString &error) {
            if (!self) return;
            if (!error.isEmpty() && !error.contains("404")) {
                // Left for the next round; the rest go on
                (*next)(i + 1);
                return;
            }
            if (it.card) {
                if (it.dirty == 2) self->m_store.removeCard(it.collection, it.uid);
                else if (auto r = self->m_store.card(it.collection, it.uid)) { r->dirty = 0; r->href = newId; r->etag.clear(); self->m_store.putCard(*r, self->m_store.photo(it.uid)); }
            } else {
                if (it.dirty == 2) self->m_store.removeEvent(it.collection, it.uid);
                else if (auto e = self->m_store.event(it.collection, it.uid)) { e->dirty = 0; e->href = newId; e->etag.clear(); self->m_store.putEvent(*e); }
            }
            (*next)(i + 1);
        };
        if (it.card) {
            if (it.dirty == 2) {
                if (it.href.isEmpty()) settle({}, {});
                else g->deleteContact(it.href, [settle](bool, const QString &e) { settle({}, e); });
            } else g->saveContact(it.href, pim::vcard::read(it.data), [settle](const QString &nid, const QString &e) { settle(nid, e); });
        } else {
            if (it.dirty == 2) {
                if (it.href.isEmpty()) settle({}, {});
                else g->deleteEvent(it.href, [settle](bool, const QString &e) { settle({}, e); });
            } else g->saveEvent(it.calendarId, it.href, pim::ical::details(it.data, 0), [settle](const QString &nid, const QString &e) { settle(nid, e); });
        }
    };
    (*next)(0);
}

// ---- web calendars -----------------------------------------------------------------------------------------

void PimService::syncWebcal(const QString &id, const QJsonObject &a)
{
    QString link = a.value("webcal").toObject().value("url").toString();
    if (link.startsWith("webcal://", Qt::CaseInsensitive)) link = "https://" + link.mid(9);
    const QUrl url(link);
    if (!pim::Dav::allowedUrl(url)) {
        finishSync(id, tr("Only https:// links can be followed."), true);
        return;
    }
    const QString cid = collectionId(id, url.toString());
    auto old = m_store.collection(cid);
    if (!old) {
        pim::Collection c{cid, id, "calendar", "webcal", url.toString(), a.value("name").toString(url.host()), nextColor()};
        c.readOnly = true;
        c.sort = 30;
        m_store.putCollection(c);
        old = c;
        changed("calendars");
    }
    State &s = m_states[id];
    if (!s.dav) {
        pim::DavConfig cfg;
        cfg.account = id;
        s.dav = std::make_shared<pim::Dav>(&m_nam, cfg);
        connect(s.dav.get(), &pim::Dav::traffic, this, [this](const QString &acc, qint64 n) { m_store.addTraffic(acc, n); });
    }
    s.dav->download(url, old->ctag, [this, id, cid](int status, const QByteArray &data, const QString &etag) {
        auto c = m_store.collection(cid);
        if (!c) { finishSync(id, {}, false); return; }
        if (status == 304) { c->synced = nowSecs(); m_store.putCollection(*c); finishSync(id, {}, false); return; }
        if (status != 200 || !pim::ical::looksLikeCalendar(data)) {
            finishSync(id, status == 200 ? tr("The link doesn’t give a calendar.") : tr("The site answered %1.").arg(status), false);
            return;
        }
        QString name;
        const QList<QByteArray> objects = pim::ical::split(data, &name);
        m_store.begin();
        QSet<QString> here;
        for (const QByteArray &o : objects) {
            pim::EventRow e;
            e.collection = cid;
            e.ics = o;
            e.uid = pim::ical::uidOf(o);
            if (e.uid.isEmpty()) continue;
            here.insert(e.uid);
            m_store.putEvent(e);
        }
        for (const pim::EventRow &e : m_store.events(cid, true))
            if (!here.contains(e.uid)) m_store.removeEvent(cid, e.uid);
        c->ctag = etag;
        c->synced = nowSecs();
        if (!name.isEmpty() && c->name == QUrl(c->url).host()) c->name = name.left(200);
        m_store.putCollection(*c);
        m_store.commit();
        changed("events");
        scheduleReminders();
        finishSync(id, {}, false);
    });
}

// ---- adding accounts (Control Panel › Accounts) ---------------------------------------------------------------

void PimService::discover(const QJsonObject &req, Reply reply)
{
    const QString kind = req.value("kind").toString("caldav");
    const QString server = req.value("server").toString().trimmed();
    const QString email = req.value("email").toString().trimmed();
    QJsonObject a{{"id", "probe"}, {"kind", kind}, {"email", email},
                  {"dav", QJsonObject{{"server", server}, {"username", req.value("username").toString(email)}, {"pin", req.value("pin").toString()}}}};
    const pim::DavConfig cfg = davConfig(a, req.value("password").toString().toUtf8(), {});
    if (!cfg.calendars.isValid() && !cfg.contacts.isValid()) {
        reply({{"error", tr("Type the server’s address.")}});
        return;
    }
    if (!pim::Dav::allowedUrl(cfg.calendars)) {
        reply({{"error", tr("Only https:// servers can be used (or a test server on this computer).")}});
        return;
    }
    auto *dav = new pim::Dav(&m_nam, cfg, this);
    dav->discover(req.value("part").toString(), [dav, reply](const pim::DavFound &f) {
        QJsonArray list;
        for (const pim::DavCollection &c : f.collections)
            list << QJsonObject{{"url", c.url.toString()}, {"kind", c.kind}, {"name", c.name}, {"color", c.color},
                                {"description", c.description}, {"readOnly", c.readOnly}, {"events", c.events}};
        QJsonObject o{{"ok", f.ok}, {"collections", list}, {"scheduling", f.scheduling}, {"principalEmail", f.principalEmail},
                      {"calendarHome", f.calendarHome.toString()}, {"contactsHome", f.contactsHome.toString()},
                      {"trustedByAuthority", f.trustedByAuthority}};
        if (!f.ok) o["error"] = f.error;
        if (!f.certificate.isEmpty()) {
            o["certificate"] = f.certificate;
            o["certificateInfo"] = f.certificateInfo;
        }
        reply(o);
        dav->deleteLater();
    });
}

void PimService::addAccount(const QJsonObject &req, Reply reply)
{
    const QString kind = req.value("kind").toString();
    const QString email = req.value("email").toString().trimmed();
    if (!(isDavKind(kind) || kind == "microsoft" || kind == "webcal")) {
        reply({{"error", tr("Zirah doesn’t know that kind of account.")}});
        return;
    }
    QString url;
    if (kind == "webcal") {
        url = req.value("url").toString().trimmed();
        if (url.startsWith("webcal://", Qt::CaseInsensitive)) url = "https://" + url.mid(9);
        if (!pim::Dav::allowedUrl(QUrl(url))) { reply({{"error", tr("Only https:// links can be followed.")}}); return; }
    } else if (email.isEmpty() && req.value("username").toString().isEmpty()) {
        reply({{"error", tr("Type your address or user name.")}});
        return;
    }
    const bool cal = req.value("calendar").toBool(true), book = req.value("contacts").toBool(kind != "webcal");
    QString id;
    pim::changeAccounts([&](QJsonArray &list) {
        // An account Mail already has for this address gets the new parts
        int at = -1;
        for (int i = 0; i < list.size(); ++i) {
            const QJsonObject x = list[i].toObject();
            if (kind != "webcal" && !email.isEmpty() && x.value("email").toString().compare(email, Qt::CaseInsensitive) == 0
                && (x.value("kind").toString() == kind || x.value("kind").toString() == "mail" || (x.value("kind").toString() == "icloud" && kind == "icloud")))
                at = i;
        }
        QJsonObject a = at >= 0 ? list[at].toObject() : QJsonObject{{"id", pim::newAccountId()}};
        id = a.value("id").toString();
        a["kind"] = kind;
        if (!email.isEmpty()) a["email"] = email;
        if (!req.value("name").toString().isEmpty()) a["name"] = req.value("name").toString();
        a["calendar"] = QJsonObject{{"on", cal}};
        a["contacts"] = QJsonObject{{"on", kind == "webcal" ? false : book}};
        if (kind == "webcal") a["webcal"] = QJsonObject{{"url", url}};
        else if (kind != "microsoft") {
            QJsonObject dav = a.value("dav").toObject();
            if (!req.value("server").toString().isEmpty()) dav["server"] = req.value("server").toString().trimmed();
            dav["username"] = req.value("username").toString(email);
            if (!req.value("pin").toString().isEmpty()) dav["pin"] = req.value("pin").toString();
            if (!req.value("calendarHome").toString().isEmpty()) dav["calendars"] = req.value("calendarHome").toString();
            if (!req.value("contactsHome").toString().isEmpty()) dav["contacts"] = req.value("contactsHome").toString();
            if (req.contains("scheduling")) dav["scheduling"] = req.value("scheduling").toBool();
            if (!req.value("principalEmail").toString().isEmpty()) dav["principalEmail"] = req.value("principalEmail").toString();
            dav["skip"] = req.value("skip").toArray();
            a["dav"] = dav;
        }
        a["label"] = pim::accountLabel(a);
        if (at >= 0) list[at] = a;
        else list << a;
        return true;
    });
    if (id.isEmpty()) { reply({{"error", tr("The list of accounts couldn’t be saved.")}}); return; }
    loadAccounts();
    m_states[id].discovered = 0;
    const QString key = kind == "google" || kind == "microsoft" ? QStringLiteral("refresh_token") : QStringLiteral("password");
    const QByteArray secret = (key == "password" ? req.value("password") : req.value("refreshToken")).toString().toUtf8();
    auto finish = [this, id, reply, kind] {
        changed("accounts");
        syncAccount(id, true);
        reply({{"ok", true}, {"account", id}});
    };
    if (secret.isEmpty() || kind == "webcal") {
        finish();
        return;
    }
    m_states[id].password.clear();
    m_states[id].accessToken.clear();
    auto self = QPointer<PimService>(this);
    std::thread([self, id, key, secret, finish, reply] {
        const bool ok = mail::SecretStore::instance().write(id, key, secret);
        QMetaObject::invokeMethod(self, [self, ok, finish, reply] {
            if (!self) return;
            if (!ok) { reply({{"error", QObject::tr("The keyring didn’t keep the password (is it locked?).")}}); return; }
            finish();
        }, Qt::QueuedConnection);
    }).detach();
}
