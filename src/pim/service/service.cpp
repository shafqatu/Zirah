#include "service.h"

#include "accountsfile.h"
#include "dropconnections.h"
#include "holidays.h"
#include "secrets.h"
#include "wire.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonDocument>
#include <QLocalSocket>

#include <cstdlib>
#include <sys/socket.h>
#include <sys/un.h>
#include <unistd.h>
#include <utility>

PimService::PimService(QObject *parent) : QObject(parent)
{
    pim::ical::init();
}

PimService::~PimService()
{
    // The apps' connections first: they're m_full's and m_mail's, which C++
    // takes apart after this, and one still open then said "disconnected",
    // read its Client (freed just before) and freed it again. Nothing of
    // theirs runs now (the finger broker's fault, 31 Dec 2026)
    zirah::dropConnections({&m_full, &m_mail});
    qDeleteAll(std::exchange(m_clients, {}));
}

bool PimService::start(QString *error)
{
    if (!m_store.open(pim::Store::defaultPath(), error)) return false;
    loadAccounts();
    ensureBuiltIns();

    // systemd's sockets (zirah-pim.socket): which is which, by the path each is bound to
    bool listening = false;
    const QByteArray pidText = qgetenv("LISTEN_PID"), fdsText = qgetenv("LISTEN_FDS");
    if (!pidText.isEmpty() && pidText.toLongLong() == qint64(::getpid())) {
        const int n = fdsText.toInt();
        for (int fd = 3; fd < 3 + n && fd < 64; ++fd) {
            sockaddr_un addr{};
            socklen_t len = sizeof addr;
            if (::getsockname(fd, reinterpret_cast<sockaddr *>(&addr), &len) != 0 || addr.sun_family != AF_UNIX) continue;
            const QString path = QString::fromLocal8Bit(addr.sun_path);
            const bool mail = path.contains("zirah-pim-mail");
            QLocalServer &server = mail ? m_mail : m_full;
            if (server.isListening()) continue;
            if (server.listen(qintptr(fd))) listening = true;
        }
        ::unsetenv("LISTEN_PID");
        ::unsetenv("LISTEN_FDS");
        ::unsetenv("LISTEN_FDNAMES");
    }
    if (!listening) {
        // Our own sockets, in folders only we can open (systemd's can't come through zirah-seal's walls)
        for (auto [server, path] : {std::pair{&m_full, pim::socketPath()}, std::pair{&m_mail, pim::mailSocketPath()}}) {
            const QString dir = QFileInfo(path).absolutePath();
            QDir().mkpath(dir);
            QFile::setPermissions(dir, QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
            {
                // One service per person: a second one leaves the first's socket alone
                QLocalSocket probe;
                probe.connectToServer(path);
                if (probe.waitForConnected(300)) {
                    if (error) *error = "already running (" + path + ")";
                    return false;
                }
            }
            QLocalServer::removeServer(path);
            if (!server->listen(path)) {
                if (error) *error = server->errorString() + " (" + path + ")";
                return false;
            }
        }
    }
    connect(&m_full, &QLocalServer::newConnection, this, [this] { accept(&m_full, false); });
    connect(&m_mail, &QLocalServer::newConnection, this, [this] { accept(&m_mail, true); });

    // accounts.json changes (Control Panel, Mail): reread and sync what's new
    m_watch.addPath(QFileInfo(pim::accountsPath()).absolutePath());
    if (QFile::exists(pim::accountsPath())) m_watch.addPath(pim::accountsPath());
    auto reread = [this] {
        if (QFile::exists(pim::accountsPath()) && !m_watch.files().contains(pim::accountsPath())) m_watch.addPath(pim::accountsPath());
        const QJsonArray before = m_accounts;
        loadAccounts();
        if (before != m_accounts) {
            ensureBuiltIns();
            changed("accounts");
            syncAll(false);
        }
    };
    connect(&m_watch, &QFileSystemWatcher::fileChanged, this, reread);
    connect(&m_watch, &QFileSystemWatcher::directoryChanged, this, reread);

    // Every 5 minutes; sooner when an app opens (it asks)
    m_syncTimer.setInterval(5 * 60 * 1000);
    connect(&m_syncTimer, &QTimer::timeout, this, [this] { syncAll(false); });
    m_syncTimer.start();
    QTimer::singleShot(1500, this, [this] { syncAll(false); });

    connect(&m_reminderTimer, &QTimer::timeout, this, &PimService::checkReminders);
    m_reminderTimer.setSingleShot(true);
    QTimer::singleShot(2000, this, &PimService::checkReminders);
    return true;
}

// ---- connections ---------------------------------------------------------------------------------

void PimService::accept(QLocalServer *server, bool mail)
{
    while (QLocalSocket *s = server->nextPendingConnection()) {
        if (m_clients.size() > 64) {
            s->disconnectFromServer();
            s->deleteLater();
            continue;
        }
        auto *c = new Client;
        c->socket = s;
        c->mail = mail;
        m_clients << c;
        connect(s, &QLocalSocket::readyRead, this, [this, c] {
            if (!c->socket) return;
            c->buffer += c->socket->readAll();
            if (c->buffer.size() > pim::kMaxFrame + 4) { c->socket->abort(); return; }
            const bool ok = pim::takeFrames(c->buffer, [this, c](const QJsonObject &req) { onFrame(c, req); });
            if (!ok && c->socket) c->socket->abort();
        });
        connect(s, &QLocalSocket::disconnected, this, [this, c] {
            m_clients.removeAll(c);
            if (c->socket) c->socket->deleteLater();
            delete c;
        });
    }
}

void PimService::send(Client *c, const QJsonObject &o)
{
    if (!m_clients.contains(c) || !c->socket) return;
    c->socket->write(pim::frame(o));
}

void PimService::push(const QJsonObject &o)
{
    for (Client *c : m_clients)
        if (c->watching && !c->mail) send(c, o);
}

void PimService::changed(const QString &what)
{
    push(QJsonObject{{"push", "changed"}, {"what", what}});
}

void PimService::onFrame(Client *c, const QJsonObject &req)
{
    const QJsonValue id = req.value("id");
    QPointer<QLocalSocket> socket = c->socket;
    Reply reply = [this, c, id, socket](const QJsonObject &answer) {
        // Only the connection that asked: a client gone meanwhile may have left its
        // address to a new one (another app), which must not get this answer
        if (!socket || !m_clients.contains(c) || c->socket != socket) return;
        QJsonObject o = answer;
        o.insert("id", id);
        send(c, o);
    };
    const QString op = req.value("op").toString();
    if (c->mail) {
        handleMail(req, reply);
        return;
    }
    if (op == "watch") {
        c->watching = true;
        reply({{"ok", true}});
        deliverPending();
        return;
    }
    handle(req, reply);
}

// ---- the questions --------------------------------------------------------------------------------

void PimService::handle(const QJsonObject &req, Reply reply)
{
    const QString op = req.value("op").toString();
    auto num = [&req](const char *k) { return pim::ical::seconds(req.value(k)); };
    auto str = [&req](const char *k) { return req.value(k).toString(); };

    // ---- overall ----
    if (op == "hello") {
        reply({{"version", 1}, {"service", "zirah-pim"}});
    } else if (op == "state") {
        reply({{"accounts", accountsInfo()}, {"calendars", calendarsInfo()}, {"addressBooks", addressBooksInfo()},
               {"country", m_store.setting("holidays.country", pim::holidays::guessCountry())},
               {"zone", QString::fromUtf8(QTimeZone::systemTimeZoneId())}});
    } else if (op == "sync") {
        if (str("account").isEmpty()) syncAll(req.value("force").toBool(true));
        else syncAccount(str("account"), true);
        reply({{"ok", true}});

    // ---- accounts (Control Panel) ----
    } else if (op == "accounts") {
        reply({{"accounts", accountsInfo()}, {"traffic", m_store.trafficToday()}});
    } else if (op == "discover") {
        discover(req, reply);
    } else if (op == "addAccount") {
        addAccount(req, reply);
    } else if (op == "removeAccount") {
        removeAccount(str("account"));
        reply({{"ok", true}});
    } else if (op == "setPart") {
        setPart(str("account"), str("part"), req.value("on").toBool());
        reply({{"ok", true}});
    } else if (op == "keepSecret") {
        // A password or sign-in token for an account, typed in Control Panel (never written to disk here)
        const QString account = str("account"), key = str("key");
        const QByteArray secret = str("secret").toUtf8();
        if (account.isEmpty() || !(key == "password" || key == "refresh_token") || secret.isEmpty()) {
            reply({{"error", tr("Nothing to keep.")}});
            return;
        }
        m_states[account].password.clear();
        m_states[account].accessToken.clear();
        auto self = QPointer<PimService>(this);
        std::thread([self, account, key, secret, reply] {
            const bool ok = mail::SecretStore::instance().write(account, key, secret);
            QMetaObject::invokeMethod(self, [self, ok, account, reply] {
                if (!self) return;
                reply(ok ? QJsonObject{{"ok", true}} : QJsonObject{{"error", tr("The keyring didn't keep it (is it locked?).")}});
                if (ok) self->syncAccount(account, true);
            }, Qt::QueuedConnection);
        }).detach();
    } else if (op == "setHolidays") {
        m_store.setSetting("holidays.country", str("country"));
        ensureBuiltIns();
        changed("calendars");
        reply({{"ok", true}});
    } else if (op == "settings") {
        reply({{"pill", m_store.setting("pill.minutes", "15").toInt()}, {"country", m_store.setting("holidays.country", pim::holidays::guessCountry())},
               {"defaultAlarm", m_store.setting("alarm.minutes", "15").toInt()}, {"defaultCalendar", m_store.setting("calendar.default", "local:calendar")}});
    } else if (op == "setSetting") {
        // The next-event pill (minutes before; 0 off), the reminder new events get, the calendar new events go in
        const QString key = str("key");
        static const QStringList allowed{"pill.minutes", "alarm.minutes", "calendar.default"};
        if (!allowed.contains(key)) { reply({{"error", tr("No such setting.")}}); return; }
        m_store.setSetting(key, str("value").left(200));
        changed(key == "pill.minutes" ? "today" : "settings");
        reply({{"ok", true}});
    } else if (op == "countries") {
        QJsonArray list;
        for (const auto &c : pim::holidays::countries()) list << QJsonObject{{"code", c.first}, {"name", c.second}};
        reply({{"countries", list}, {"guess", pim::holidays::guessCountry()}});

    // ---- calendars ----
    } else if (op == "calendars") {
        reply({{"calendars", calendarsInfo()}});
    } else if (op == "setCalendar") {
        auto c = m_store.collection(str("calendar"));
        if (!c) { reply({{"error", tr("No such calendar.")}}); return; }
        if (req.contains("enabled")) c->enabled = req.value("enabled").toBool();
        if (req.contains("color")) c->color = str("color").left(9);
        if (req.contains("name") && c->source == "local") c->name = str("name").left(200);
        m_store.putCollection(*c);
        changed(c->kind == "contacts" ? "contacts" : "calendars");
        reply({{"ok", true}});
    } else if (op == "newCalendar") {
        pim::Collection c;
        c.id = "local:" + pim::newAccountId();
        c.account = "local";
        c.kind = req.value("kind").toString("calendar") == "contacts" ? "contacts" : "calendar";
        c.source = "local";
        c.name = str("name").trimmed().left(200);
        if (c.name.isEmpty()) c.name = tr("New calendar");
        c.color = str("color").isEmpty() ? nextColor() : str("color");
        c.sort = 50;
        m_store.putCollection(c);
        changed("calendars");
        reply({{"ok", true}, {"calendar", c.id}});
    } else if (op == "deleteCalendar") {
        auto c = m_store.collection(str("calendar"));
        if (!c || c->source != "local") { reply({{"error", tr("Only calendars on this computer can be removed here.")}}); return; }
        m_store.removeCollection(c->id);
        changed("calendars");
        reply({{"ok", true}});
    } else if (op == "occurrences") {
        QStringList only;
        for (const QJsonValue &v : req.value("calendars").toArray()) only << v.toString();
        reply({{"occurrences", occurrences(num("from"), num("to"), only)}});
    } else if (op == "event") {
        const QJsonObject d = eventDetails(str("calendar"), str("uid"), num("recurrenceId"));
        reply(d.isEmpty() ? QJsonObject{{"error", tr("This event isn't there any more.")}} : QJsonObject{{"event", d}});
    } else if (op == "saveEvent") {
        saveEvent(req, reply);
    } else if (op == "deleteEvent") {
        deleteEvent(req, reply);
    } else if (op == "moveEvent") {
        moveEvent(req, reply);
    } else if (op == "importPreview") {
        reply(importPreview(str("text").toUtf8(), str("calendar")));
    } else if (op == "import") {
        reply(importEvents(str("text").toUtf8(), str("calendar")));
    } else if (op == "export") {
        QList<QByteArray> objects;
        QString name;
        for (const QJsonValue &v : req.value("calendars").toArray()) {
            for (const pim::EventRow &e : m_store.events(v.toString())) objects << e.ics;
            if (auto c = m_store.collection(v.toString())) name = c->name;
        }
        reply({{"text", QString::fromUtf8(pim::ical::join(objects, req.value("calendars").toArray().size() == 1 ? name : tr("Calendars")))},
               {"count", objects.size()}});
    } else if (op == "search") {
        QJsonArray out;
        for (const pim::EventRow &e : m_store.searchEvents(str("text"), 50)) {
            auto c = m_store.collection(e.collection);
            if (!c) continue;
            out << QJsonObject{{"uid", e.uid}, {"calendar", e.collection}, {"summary", e.summary}, {"location", e.location},
                               {"start", double(e.start)}, {"allDay", e.allDay}, {"color", c->color}, {"recurring", e.recurring}};
        }
        reply({{"results", out}});
    } else if (op == "today") {
        reply(today());
    } else if (op == "holidayCheck") {
        QByteArray ics = str("ics").toUtf8();
        if (ics.isEmpty()) {
            QString uid;
            ics = pim::ical::newEvent(req.value("fields").toObject(), &uid);
        }
        reply({{"clashes", holidayClashes(ics, num("from"))}});
    } else if (op == "ruleWords") {
        reply({{"words", pim::ical::ruleWords(str("rule"), num("start"), req.value("allDay").toBool())}});
    } else if (op == "subscribe") {
        // A web calendar by link: a read-only account of its own, checked daily
        QJsonObject add{{"kind", "webcal"}, {"url", str("url")}, {"name", str("name")}};
        addAccount(add, reply);

    // ---- contacts ----
    } else if (op == "addressBooks") {
        reply({{"addressBooks", addressBooksInfo()}});
    } else if (op == "people") {
        reply(peopleList(req));
    } else if (op == "card") {
        const QJsonObject d = cardDetails(str("uid"));
        reply(d.isEmpty() ? QJsonObject{{"error", tr("This card isn't there any more.")}} : QJsonObject{{"card", d}});
    } else if (op == "photo") {
        const QByteArray p = m_store.photo(str("uid"));
        reply({{"photo", QString::fromLatin1(p.toBase64())}});
    } else if (op == "saveCard") {
        saveCard(req, reply);
    } else if (op == "deleteCard") {
        deleteCard(req, reply);
    } else if (op == "favourite") {
        m_store.setFavourite(str("uid"), req.value("on").toBool());
        changed("contacts");
        reply({{"ok", true}});
    } else if (op == "cardsImportPreview") {
        reply(cardsImportPreview(str("text").toUtf8(), str("format")));
    } else if (op == "cardsImport") {
        reply(cardsImport(str("text").toUtf8(), str("format"), str("book")));
    } else if (op == "cardsExport") {
        reply(cardsExport(req));
    } else if (op == "duplicates") {
        reply({{"pairs", duplicates()}});
    } else if (op == "linkCards") {
        m_store.link(str("a"), str("b"));
        changed("contacts");
        reply({{"ok", true}});
    } else if (op == "unlinkCard") {
        m_store.unlink(str("uid"));
        changed("contacts");
        reply({{"ok", true}});
    } else if (op == "notSame") {
        m_store.notSame(str("a"), str("b"));
        reply({{"ok", true}});
    } else if (op == "mergeCards") {
        reply(mergeCards(req));
    } else if (op == "complete") {
        reply({{"people", complete(str("text"), qBound(1, req.value("limit").toInt(8), 50))}});

    // ---- the shell's reminders ----
    } else if (op == "snooze" || op == "dismiss") {
        const QString key = str("key");
        for (int i = m_pending.size() - 1; i >= 0; --i)
            if (m_pending[i].note.value("key").toString() == key) m_pending.removeAt(i);
        if (op == "snooze") {
            Pending p;
            p.note = req.value("note").toObject();
            p.note["key"] = key;
            p.note["snoozed"] = true;
            p.note["missed"] = false;
            p.at = QDateTime::currentSecsSinceEpoch() + 60 * qBound(1, req.value("minutes").toInt(5), 24 * 60);
            m_pending << p;
            scheduleReminders();
        }
        reply({{"ok", true}});

    // ---- Nearby Share ----
    } else if (op == "deviceName") {
        reply(deviceName(str("key")));
    } else if (op == "linkDevice") {
        m_store.linkDevice(str("key").left(200), str("uid"), str("device"));
        reply({{"ok", true}});
    } else if (op == "peopleNamed") {
        QJsonArray out;
        const QString t = str("text").trimmed().toLower();
        for (const pim::CardRow &r : m_store.cards({})) {
            if (out.size() >= 8) break;
            if (!t.isEmpty() && !r.name.toLower().contains(t)) continue;
            out << QJsonObject{{"uid", r.uid}, {"name", r.name}, {"org", r.org}};
        }
        reply({{"people", out}});

    // ---- Mail's questions, also on this socket (the apps' own tests) ----
    } else if (op == "invitation" || op == "answer" || op == "wroteTo" || op == "restore") {
        handleMail(req, reply);
    } else {
        reply({{"error", tr("Zirah's calendar service doesn't know \"%1\".").arg(op.left(40))}});
    }
}

// Mail's narrow door: nothing else is answered here
void PimService::handleMail(const QJsonObject &req, Reply reply)
{
    const QString op = req.value("op").toString();
    if (op == "complete") {
        reply({{"people", complete(req.value("text").toString().left(200), qBound(1, req.value("limit").toInt(8), 8))}});
    } else if (op == "wroteTo") {
        int n = 0;
        for (const QJsonValue &v : req.value("people").toArray()) {
            if (++n > 100) break;
            const QJsonObject p = v.toObject();
            m_store.wroteTo(p.value("email").toString(), p.value("name").toString());
        }
        reply({{"ok", true}});
    } else if (op == "invitation") {
        invitation(req, reply);
    } else if (op == "answer") {
        answer(req, reply);
    } else if (op == "restore") {
        // "Keep it anyway" after a cancellation took an event off
        const QString uid = req.value("uid").toString();
        const QByteArray ics = m_cancelled.take(uid);
        const QString calendar = req.value("calendar").toString();
        auto c = m_store.collection(calendar);
        if (ics.isEmpty() || !c) { reply({{"error", tr("There's nothing to put back.")}}); return; }
        pim::EventRow e;
        e.collection = c->id;
        e.ics = ics;
        e.dirty = c->source == "local" ? 0 : 1;
        if (auto old = m_store.event(c->id, uid)) { e.href = old->href; e.etag = old->etag; }
        m_store.putEvent(e);
        eventChanged(*c);
        reply({{"ok", true}});
    } else {
        reply({{"error", tr("Mail may not ask that.")}});
    }
}

// ---- accounts ---------------------------------------------------------------------------------------

void PimService::loadAccounts()
{
    m_accounts = pim::readAccounts();
    QSet<QString> ids;
    for (const QJsonValue &v : m_accounts) ids.insert(v.toObject().value("id").toString());
    // Accounts removed elsewhere (Control Panel, Mail): their calendars and cards go
    for (const pim::Collection &c : m_store.collections())
        if (c.source != "local" && c.source != "holidays" && c.source != "birthdays" && !ids.contains(c.account)) m_store.removeCollection(c.id);
    for (auto it = m_states.begin(); it != m_states.end();)
        it = ids.contains(it.key()) ? std::next(it) : m_states.erase(it);
}

QJsonObject PimService::account(const QString &id) const
{
    return pim::findAccount(m_accounts, id);
}

void PimService::ensureBuiltIns()
{
    // The built-in calendars' and address book's names are written in the
    // language of the day they were made; they follow the person's language
    // later on, unless the person gave them a name of their own (Rename)
    const auto named = [this](pim::Collection &c, const char *english, const QString &words) {
        const QString key = QStringLiteral("builtin.name.") + c.id;
        QString ours = m_store.setting(key);
        if (ours.isEmpty()) {
            // (made before names followed the language: one of the built-in names is ours,
            // anything else the person typed)
            ours = c.name == QLatin1String(english) || c.name == words ? c.name : QStringLiteral("\u2063");
            m_store.setSetting(key, ours);
        }
        if (c.name != ours || c.name == words) return false;
        c.name = words;
        m_store.setSetting(key, words);
        return true;
    };
    // On this computer: one calendar and one address book to start with
    bool cal = false, book = false;
    for (pim::Collection c : m_store.collections()) {
        if (c.source != "local") continue;
        (c.kind == "calendar" ? cal : book) = true;
        if (c.id == QLatin1String("local:calendar") && named(c, "Personal", tr("Personal"))) m_store.putCollection(c);
        if (c.id == QLatin1String("local:contacts") && named(c, "Here only", tr("Here only"))) m_store.putCollection(c);
    }
    if (!cal) {
        pim::Collection c{"local:calendar", "local", "calendar", "local", {}, tr("Personal"), "#16A34A"};
        c.sort = 50;
        m_store.setSetting(QStringLiteral("builtin.name.") + c.id, c.name);
        m_store.putCollection(c);
    }
    if (!book) {
        pim::Collection c{"local:contacts", "local", "contacts", "local", {}, tr("Here only"), "#64748B"};
        c.sort = 50;
        m_store.setSetting(QStringLiteral("builtin.name.") + c.id, c.name);
        m_store.putCollection(c);
    }
    {
        auto b = m_store.collection("birthdays");
        pim::Collection c = b ? *b : pim::Collection{"birthdays", "birthdays", "calendar", "birthdays", {}, tr("Birthdays"), "#DB2777"};
        c.readOnly = true;
        c.sort = 90;
        const bool renamed = named(c, "Birthdays", tr("Birthdays"));
        const QString from = tr("from Contacts");
        if (!b || renamed || c.description != from) { c.description = from; m_store.putCollection(c); }
    }
    const QString country = m_store.setting("holidays.country", pim::holidays::guessCountry());
    auto h = m_store.collection("holidays");
    pim::Collection c = h ? *h : pim::Collection{"holidays", "holidays", "calendar", "holidays", {}, tr("Holidays"), "#D97706"};
    c.readOnly = true;
    c.sort = 91;
    c.url = country;
    const bool renamed = named(c, "Holidays", tr("Holidays"));
    c.description = country.isEmpty() ? tr("choose a country") : pim::holidays::countryName(country);
    if (!h || renamed || h->url != country || h->description != c.description) m_store.putCollection(c);
}

QJsonArray PimService::accountsInfo()
{
    QJsonArray out;
    for (const QJsonValue &v : m_accounts) {
        const QJsonObject a = v.toObject();
        const QString id = a.value("id").toString();
        const State &s = m_states[id];
        QJsonObject o{{"id", id}, {"kind", a.value("kind")}, {"email", a.value("email")}, {"label", pim::accountLabel(a)},
                      {"status", s.syncing ? QStringLiteral("syncing") : s.status}, {"problem", s.problem}, {"synced", double(s.synced)}};
        const QJsonObject mail = a.value("mail").toObject();
        o["mail"] = QJsonObject{{"present", !mail.isEmpty()}, {"on", !mail.isEmpty() && mail.value("on").toBool(true)},
                                {"possible", a.value("kind").toString() != "webcal" && a.value("kind").toString() != "caldav"
                                                 && a.value("kind").toString() != "nextcloud"}};
        int calendars = 0, people = 0;
        for (const pim::Collection &c : m_store.collections())
            if (c.account == id) {
                if (c.kind == "calendar") ++calendars;
                else people += m_store.countCards(c.id);
            }
        const bool canCal = a.value("kind").toString() != "mail";
        const bool canBook = canCal && a.value("kind").toString() != "webcal";
        o["calendar"] = QJsonObject{{"on", a.value("calendar").toObject().value("on").toBool(false)}, {"possible", canCal}, {"count", calendars}};
        o["contacts"] = QJsonObject{{"on", a.value("contacts").toObject().value("on").toBool(false)}, {"possible", canBook}, {"count", people}};
        o["server"] = a.value("dav").toObject().value("server").toString(a.value("webcal").toObject().value("url").toString());
        o["username"] = a.value("dav").toObject().value("username").toString();
        o["pinned"] = !a.value("dav").toObject().value("pin").toString().isEmpty();
        o["scheduling"] = a.value("dav").toObject().value("scheduling").toBool();
        out << o;
    }
    // On this computer: always there
    int calendars = 0, people = 0;
    for (const pim::Collection &c : m_store.collections())
        if (c.account == "local" || c.account == "birthdays" || c.account == "holidays") {
            if (c.kind == "calendar") ++calendars;
            else people += m_store.countCards(c.id);
        }
    out << QJsonObject{{"id", "local"}, {"kind", "local"}, {"label", tr("On this computer")}, {"email", ""}, {"status", "local"},
                       {"mail", QJsonObject{{"possible", false}}}, {"calendar", QJsonObject{{"on", true}, {"possible", true}, {"count", calendars}}},
                       {"contacts", QJsonObject{{"on", true}, {"possible", true}, {"count", people}}}};
    return out;
}

void PimService::setPart(const QString &id, const QString &part, bool on)
{
    if (part != "mail" && part != "calendar" && part != "contacts") return;
    pim::changeAccounts([&](QJsonArray &list) {
        for (int i = 0; i < list.size(); ++i) {
            QJsonObject a = list[i].toObject();
            if (a.value("id").toString() != id) continue;
            QJsonObject p = a.value(part).toObject();
            if (part == "mail" && p.isEmpty()) return false;   // Mail's settings come from Mail's own sign-in
            p["on"] = on;
            a[part] = p;
            list[i] = a;
            return true;
        }
        return false;
    });
    loadAccounts();
    if (!on && part != "mail") {
        // Turned off: that part's copies leave this computer (the server keeps its own)
        for (const pim::Collection &c : m_store.collections())
            if (c.account == id && ((part == "calendar" && c.kind == "calendar") || (part == "contacts" && c.kind == "contacts")))
                m_store.removeCollection(c.id);
        m_states[id].discovered = 0;
    }
    changed("accounts");
    if (on) syncAccount(id, true);
}

void PimService::removeAccount(const QString &id)
{
    if (id.isEmpty() || id == "local") return;
    pim::changeAccounts([&](QJsonArray &list) {
        for (int i = 0; i < list.size(); ++i)
            if (list[i].toObject().value("id").toString() == id) { list.removeAt(i); return true; }
        return false;
    });
    m_store.removeAccount(id);
    m_states.remove(id);
    std::thread([id] { mail::SecretStore::instance().removeAccount(id); }).detach();
    loadAccounts();
    changed("accounts");
}
