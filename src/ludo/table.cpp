// SPDX-License-Identifier: GPL-3.0-or-later
#include "table.h"
#include "engine/lines.h"
#include "net/finder.h"
#include "net/host.h"
#include "net/link.h"
#include "net/wire.h"

#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QLocale>
#include <QNetworkInterface>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSettings>
#include <QStandardPaths>
#include <QSysInfo>

#include <memory>
#include <pwd.h>
#include <unistd.h>

using namespace ludo;

namespace
{
const QString kSecurity = QStringLiteral("org.zirah.Security");
const QString kSecurityPath = QStringLiteral("/org/zirah/Security");
const QString kSecurityIface = QStringLiteral("org.zirah.Security1");
constexpr int kHereSeconds = 4 * 3600;   // "Open here for this game": the game, at most four hours

QString dataDir() { return QDir::homePath() + QStringLiteral("/.local/share/zirah/ludo"); }

QString firstName()
{
    if (const passwd *pw = getpwuid(getuid())) {
        const QString full = QString::fromUtf8(pw->pw_gecos).section(u',', 0, 0).simplified();
        if (!full.isEmpty()) return cleanName(full.section(u' ', 0, 0));
        QString user = QString::fromLocal8Bit(pw->pw_name);
        if (!user.isEmpty()) user[0] = user[0].toUpper();
        return cleanName(user);
    }
    return {};
}

// The computer's own name, as the person set it (Control Panel › About)
QString computerName()
{
    QFile f(QStringLiteral("/etc/machine-info"));
    if (f.open(QIODevice::ReadOnly))
        for (const QByteArray &line : f.readAll().split('\n'))
            if (line.startsWith("PRETTY_HOSTNAME=")) {
                QString v = QString::fromUtf8(line.mid(16)).trimmed();
                if (v.startsWith(u'"') && v.endsWith(u'"') && v.size() >= 2) v = v.mid(1, v.size() - 2);
                if (!cleanName(v).isEmpty()) return cleanName(v);
            }
    return cleanName(QSysInfo::machineHostName());
}

QVariantMap toMap(const QJsonObject &o) { return o.toVariantMap(); }
bool running(const QString &phase) { return phase == QLatin1String("roll") || phase == QLatin1String("move") || phase == QLatin1String("pass"); }
} // namespace

Table::Table(QObject *parent)
    : QObject(parent)
{
    m_name = firstName();
    m_device = computerName();
    m_match = new Match(this);
    loadSetup();
    loadScores();
    QDBusConnection bus = QDBusConnection::systemBus();
    if (bus.isConnected())
        bus.connect(kSecurity, kSecurityPath, kSecurityIface, QStringLiteral("Changed"), this, SLOT(followNetwork()));
    connect(&m_netPoll, &QTimer::timeout, this, &Table::followNetwork);
    m_netPoll.start(30000);
    followNetwork();
    m_role = QString();
}

Table::~Table()
{
    const QSignalBlocker quiet(this);
    closeAll();
}

// ---- what the window shows ---------------------------------------------------------

QVariantMap Table::state() const
{
    QVariantMap s;
    if (m_role == QLatin1String("guest")) s = toMap(m_link ? m_link->state() : m_lastState);
    else s = toMap(m_match->state());
    s.insert(QStringLiteral("says"), says());
    return s;
}

QVariantList Table::says() const
{
    if (m_role == QLatin1String("guest") && m_link) return m_link->says().toVariantList();
    if (m_host) return m_host->says().toVariantList();
    return {};
}

bool Table::localSeat(int colour) const
{
    if (m_role == QLatin1String("guest")) return m_link && m_link->you() == colour;
    const Seat s = m_match->seat(colour);
    return s.kind == QLatin1String("you") || s.kind == QLatin1String("here");
}

QVariantList Table::you() const
{
    QVariantList out;
    for (int c = 0; c < kColours; ++c)
        if (localSeat(c)) out.append(c);
    return out;
}

int Table::localTurn() const
{
    const QVariantMap s = state();
    if (!running(s.value(QStringLiteral("phase")).toString()) || s.value(QStringLiteral("paused")).toBool()) return -1;
    const int turn = s.value(QStringLiteral("turn")).toInt();
    if (!localSeat(turn) || s.value(QStringLiteral("computer")).toBool()) return -1;
    return turn;
}

bool Table::myTurn() const { return localTurn() >= 0; }

void Table::setMyName(const QString &name)
{
    const QString n = cleanName(name);
    if (n.isEmpty() || n == m_name) return;
    m_name = n;
    for (int c = 0; c < kColours; ++c) {
        Seat s = m_match->seat(c);
        if (s.kind == QLatin1String("you")) {
            s.name = n;
            m_match->setSeat(c, s);
        }
    }
    if (m_host) m_host->setInfo(m_name, m_device);
    QSettings().setValue(QStringLiteral("name"), n);
    emit nameChanged();
}

QVariantMap Table::door() const
{
    if (!m_demo.isEmpty()) return m_demoDoor;
    const bool here = !m_netId.isEmpty() && m_hereNet == m_netId;
    QVariantMap d{{"network", m_netName}, {"trusted", m_trusted}, {"here", here}, {"open", !m_netId.isEmpty() && (m_trusted || here)},
                  {"securityd", m_securityd}, {"connected", !m_netId.isEmpty() && !m_address.isNull()},
                  {"nearby", m_letNearby}};   // "Let people nearby join", as last chosen
    if (m_host) {
        d.insert(QStringLiteral("listening"), m_host->listening());
        // (letting: phones and typed addresses come in whether or not games
        // nearby show it, so "Stop letting people in" is there either way)
        d.insert(QStringLiteral("letting"), m_host->letting());
        d.insert(QStringLiteral("address"), m_host->address());
        d.insert(QStringLiteral("code"), m_host->code());
        d.insert(QStringLiteral("url"), m_host->pageUrl());
        d.insert(QStringLiteral("phones"), m_host->phonesIn());
        d.insert(QStringLiteral("port"), int(kPort));
        int in = 0;
        for (const Visitor &v : m_host->visitors()) in += v.status == QLatin1String("in");
        d.insert(QStringLiteral("joined"), in);
    }
    return d;
}

QVariantList Table::visitors() const
{
    if (!m_demo.isEmpty()) return m_demoVisitors;
    QVariantList out;
    if (!m_host) return out;
    for (const Visitor &v : m_host->visitors())
        out.append(QVariantMap{{"id", int(v.id)}, {"name", v.name}, {"colour", v.status == QLatin1String("in") ? v.colour : v.wants},
                               {"via", v.via}, {"device", v.device}, {"address", v.address}, {"status", v.status}});
    return out;
}

QVariantList Table::games() const
{
    if (!m_demo.isEmpty()) return m_demoGames;
    QVariantList out;
    if (!m_finder || m_host) return out;
    QList<FoundGame> list = m_finder->games();
    std::sort(list.begin(), list.end(), [](const FoundGame &a, const FoundGame &b) { return a.name < b.name; });
    for (const FoundGame &g : list)
        out.append(QVariantMap{{"id", g.id}, {"name", g.name}, {"device", g.device}, {"kind", g.kind}, {"open", g.open},
                               {"started", g.started}, {"address", g.address.toString()}});
    return out;
}

bool Table::looking() const { return !m_demo.isEmpty() || (m_finder && !m_host && m_finder->running()); }

QVariantMap Table::join() const
{
    if (!m_demo.isEmpty()) return m_demoJoin;
    if (!m_link) return {};
    return {{"status", m_link->status()}, {"why", m_link->why()}, {"room", toMap(m_link->room())}, {"host", m_link->hostName()},
            {"address", m_link->address()}, {"you", m_link->you()}};
}

QVariantList Table::scores() const { return m_scores; }

QVariantList Table::dropped() const
{
    QVariantList out;
    if (m_role != QLatin1String("host") && m_demo.isEmpty()) return out;
    const QString phase = m_match->phase();
    if (!running(phase)) return out;
    for (int c = 0; c < kColours; ++c) {
        const Seat s = m_match->seat(c);
        if (s.nearby() && !s.connected && !m_seenDrops.contains(c)) out.append(c);
    }
    return out;
}

void Table::setSound(bool on)
{
    if (m_sound == on) return;
    m_sound = on;
    QSettings().setValue(QStringLiteral("sound"), on);
    emit soundChanged();
}

void Table::setWooden(bool on)
{
    if (m_wooden == on) return;
    m_wooden = on;
    QSettings().setValue(QStringLiteral("wooden"), on);
    emit soundChanged();
}

void Table::setProblem(const QString &p)
{
    if (m_problem == p) return;
    m_problem = p;
    emit problemChanged();
}

QString Table::shortFingerprint() const { return Identity::shortForm(m_identity.fingerprint()); }

QString Table::lineText(const QString &kind, int who, int other, const QString &whoName, const QString &otherName) const
{
    const auto role = [](int r) { return r == 1 ? ludo::Who::You : r == 2 ? ludo::Who::Computer : ludo::Who::Named; };
    return ludo::lineText(kind, role(who), role(other), whoName, otherName);
}

// The phone page's words, in this computer's language: the page asks for
// them (GET /api/words) and falls back on English for any it doesn't get
QJsonObject Table::phoneWords() const
{
    const QStringList words{
        tr("%1 (you)", "a Ludo player's name: the one reading it"),
        tr("%1 home"),
        tr("%1 isn’t letting people in now."),
        tr("%1 said no this time."),
        tr("%1 wins!"),
        tr("%1’s game"),
        tr("%1’s turn"),
        tr("Game over"),
        tr("Give a first name first."),
        tr("Lost the Wi-Fi: trying again…"),
        tr("Ludo board"),
        tr("Ludo on a Zirah computer"),
        tr("Move this piece"),
        tr("Pick a free seat first."),
        tr("Someone else took that seat. Pick another."),
        tr("That code word isn’t right."),
        tr("The computer"),
        tr("The game doesn’t know this browser any more. Ask again."),
        tr("The game has started: nobody new can join it."),
        tr("The game is full."),
        tr("The host ended the game"),
        tr("The link to the game closed."),
        tr("This page comes from %1’s computer on your Wi-Fi, not the internet. It sends only your name, moves and reactions. Others on this Wi-Fi could read those; nothing private goes over it."),
        tr("Too many tries: wait a minute."),
        tr("Waiting for %1 to let you in…"),
        tr("You rolled %1: tap a piece with a ring"),
        tr("Your turn: roll the dice"),
        tr("You’re in. %1 starts the game when everyone is there."),
        tr("away: the computer plays for now"),
        tr("Ask to join"),
        tr("Cancel"),
        tr("Code word"),
        tr("Leave the game"),
        tr("Pick a seat"),
        tr("Players"),
        tr("Roll"),
        tr("Say something"),
        tr("Your name", "a Ludo player's first name"),
        tr("filled in from the QR code"),
        tr("Red"),
        tr("Green"),
        tr("Yellow"),
        tr("Blue"),
        tr("free", "a Ludo seat nobody has yet"),
        tr("computer"),
        tr("asked for"),
        tr("no one"),
        tr("taken", "a Ludo seat someone already has"),
        tr("Nice!"),
        tr("Good luck"),
        tr("Oops"),
        tr("Well played"),
        // A turn nobody can play, and a seat the computer plays for someone
        tr("You", "a Ludo seat played at this computer"),
        tr("The turn passes to the next player."),
        tr("The computer is playing for you"),
        tr("Tap Play again to take your seat back."),
        tr("The computer plays for %1 now"),
        tr("Play again", "Ludo: take your seat back from the computer"),
        tr("the computer plays for now"),
        // "Roll all your 6s first": the turn's rolls, used in any order
        tr("You rolled a 6: roll again"),
        tr("Tap a dice, then a piece with a ring"),
        tr("No piece can move with what’s left"),
        tr("Move with the %1", "Ludo: one of the turn's rolls, %1 its number"),
    };
    static const char *const keys[] = {
        "%1 (you)",
        "%1 home",
        "%1 isn’t letting people in now.",
        "%1 said no this time.",
        "%1 wins!",
        "%1’s game",
        "%1’s turn",
        "Game over",
        "Give a first name first.",
        "Lost the Wi-Fi: trying again…",
        "Ludo board",
        "Ludo on a Zirah computer",
        "Move this piece",
        "Pick a free seat first.",
        "Someone else took that seat. Pick another.",
        "That code word isn’t right.",
        "The computer",
        "The game doesn’t know this browser any more. Ask again.",
        "The game has started: nobody new can join it.",
        "The game is full.",
        "The host ended the game",
        "The link to the game closed.",
        "This page comes from %1’s computer on your Wi-Fi, not the internet. It sends only your name, moves and reactions. Others on this Wi-Fi could read those; nothing private goes over it.",
        "Too many tries: wait a minute.",
        "Waiting for %1 to let you in…",
        "You rolled %1: tap a piece with a ring",
        "Your turn: roll the dice",
        "You’re in. %1 starts the game when everyone is there.",
        "away: the computer plays for now",
        "Ask to join",
        "Cancel",
        "Code word",
        "Leave the game",
        "Pick a seat",
        "Players",
        "Roll",
        "Say something",
        "Your name",
        "filled in from the QR code",
        "Red",
        "Green",
        "Yellow",
        "Blue",
        "free",
        "computer",
        "asked for",
        "no one",
        "taken",
        "Nice!",
        "Good luck",
        "Oops",
        "Well played",
        "You",
        "The turn passes to the next player.",
        "The computer is playing for you",
        "Tap Play again to take your seat back.",
        "The computer plays for %1 now",
        "Play again",
        "the computer plays for now",
        "You rolled a 6: roll again",
        "Tap a dice, then a piece with a ring",
        "No piece can move with what’s left",
        "Move with the %1",
    };
    static_assert(sizeof(keys) / sizeof(keys[0]) == 63, "every phone word has its key");
    // (the page puts names in for %1 and %2; languages written from the
    // right have %L1 and %L2 in their translations, for the digits)
    static const QRegularExpression localDigits(QStringLiteral("%L([12])"));
    QJsonObject out;
    for (qsizetype i = 0; i < words.size() && i < qsizetype(sizeof(keys) / sizeof(keys[0])); ++i)
        out.insert(QString::fromUtf8(keys[i]), QString(words.at(i)).replace(localDigits, QStringLiteral("%\\1")));
    // The last move, under the turn (as in the window's Last moves): every
    // line's sentence, as engine/lines.h picks them, "kind/who/other"
    QJsonObject lines = ludo::lineSentences();
    for (auto it = lines.begin(); it != lines.end(); ++it) it.value() = it.value().toString().replace(localDigits, QStringLiteral("%\\1"));
    out.insert(QStringLiteral("@lines"), lines);
    out.insert(QStringLiteral("@dir"), QLocale().textDirection() == Qt::RightToLeft ? QStringLiteral("rtl") : QStringLiteral("ltr"));
    out.insert(QStringLiteral("@lang"), QLocale().bcp47Name());
    return out;
}

// ---- setting up ----------------------------------------------------------------------

void Table::loadSetup()
{
    QSettings st;
    const QString name = cleanName(st.value(QStringLiteral("name")).toString());
    if (!name.isEmpty()) m_name = name;
    m_sound = st.value(QStringLiteral("sound"), true).toBool();
    m_wooden = st.value(QStringLiteral("wooden"), false).toBool();
    m_letNearby = st.value(QStringLiteral("letNearby"), true).toBool();
}

void Table::saveSetup()
{
    QSettings st;
    QJsonArray seats;
    for (int c = 0; c < kColours; ++c) {
        const Seat s = m_match->seat(c);
        QString kind = s.kind;
        if (s.nearby() && s.filled) kind = QStringLiteral("nearby");
        seats.append(QJsonObject{{"kind", kind}, {"level", int(s.level)}, {"name", s.kind == QLatin1String("here") ? s.name : QString()}});
    }
    st.setValue(QStringLiteral("seats"), QString::fromUtf8(QJsonDocument(seats).toJson(QJsonDocument::Compact)));
    st.setValue(QStringLiteral("rules"), QString::fromUtf8(QJsonDocument(rulesJson(m_match->rules())).toJson(QJsonDocument::Compact)));
}

void Table::newGame()
{
    closeAll();
    delete m_match;
    m_match = new Match(this);
    m_match->setPace(qEnvironmentVariableIsSet("ZIRAH_LUDO_PACE") ? qEnvironmentVariableIntValue("ZIRAH_LUDO_PACE") : 900);
    connect(m_match, &Match::changed, this, &Table::hostChanged);
    connect(m_match, &Match::happened, this, [this](const QJsonObject &line) { emit happened(line.toVariantMap()); });
    connect(m_match, &Match::ended, this, [this](int winner) {
        // The door closes the moment the game ends; those linked stay for "Play again"
        if (m_finder) m_finder->stop();
        shutDoor();
        if (winner >= 0) recordScores(winner);
        emit doorChanged();
    });
    QSettings st;
    const QJsonArray seats = QJsonDocument::fromJson(st.value(QStringLiteral("seats")).toString().toUtf8()).array();
    const QStringList kinds{QStringLiteral("you"), QStringLiteral("nearby"), QStringLiteral("nearby"), QStringLiteral("computer")};
    for (int c = 0; c < kColours; ++c) {
        const QJsonObject o = seats.at(c).toObject();
        Seat s;
        s.kind = o.value(QLatin1String("kind")).toString(kinds.at(c));
        if (!QStringList{"you", "here", "nearby", "computer", "empty"}.contains(s.kind)) s.kind = kinds.at(c);
        s.level = Level(qBound(0, o.value(QLatin1String("level")).toInt(1), 2));
        s.name = s.kind == QLatin1String("you") ? m_name : s.kind == QLatin1String("here") ? cleanName(o.value(QLatin1String("name")).toString()) : QString();
        s.via = s.kind == QLatin1String("computer") ? QStringLiteral("computer") : s.kind == QLatin1String("nearby") ? QString() : QStringLiteral("here");
        m_match->setSeat(c, s);
    }
    bool hasYou = false;
    for (int c = 0; c < kColours; ++c) hasYou = hasYou || m_match->seat(c).kind == QLatin1String("you");
    if (!hasYou) setSeat(0, QStringLiteral("you"));
    m_match->setRules(rulesFrom(QJsonDocument::fromJson(st.value(QStringLiteral("rules")).toString().toUtf8()).object()));
    m_seenDrops.clear();
    m_role = QStringLiteral("setup");
    setProblem({});
    emit changed();
    emit doorChanged();
    emit visitorsChanged();
}

void Table::setSeat(int colour, const QString &kind, int level, const QString &name)
{
    if (colour < 0 || colour >= kColours || m_match->phase() != QLatin1String("waiting")) return;
    if (!QStringList{"you", "here", "nearby", "computer", "empty"}.contains(kind)) return;
    Seat s = m_match->seat(colour);
    if (s.nearby() && s.filled && kind != QLatin1String("nearby")) return;   // someone has it: they leave it first
    if (kind == QLatin1String("you")) {
        // One "you": an earlier one becomes someone here
        for (int c = 0; c < kColours; ++c) {
            Seat o = m_match->seat(c);
            if (c != colour && o.kind == QLatin1String("you")) {
                o.kind = QStringLiteral("here");
                o.name.clear();
                m_match->setSeat(c, o);
            }
        }
    }
    s.kind = kind;
    s.level = Level(qBound(0, level, 2));
    s.name = kind == QLatin1String("you") ? m_name : kind == QLatin1String("here") ? cleanName(name) : QString();
    s.via = kind == QLatin1String("computer") ? QStringLiteral("computer") : kind == QLatin1String("nearby") ? QString() : QStringLiteral("here");
    s.filled = false;
    s.connected = true;
    m_match->setSeat(colour, s);
    // Teams need four players: an empty seat goes to the computer
    if (m_match->rules().teams && kind == QLatin1String("empty")) setSeat(colour, QStringLiteral("computer"), 1);
    saveSetup();
    if (m_finder && m_host) m_finder->announce();
}

void Table::setRules(const QVariantMap &rules)
{
    if (m_match->phase() != QLatin1String("waiting")) return;
    const Rules r = rulesFrom(QJsonObject::fromVariantMap(rules));
    m_match->setRules(r);
    if (r.teams)
        for (int c = 0; c < kColours; ++c)
            if (!m_match->seat(c).playing()) setSeat(c, QStringLiteral("computer"), 1);
    if (rules.contains(QStringLiteral("wooden"))) setWooden(rules.value(QStringLiteral("wooden")).toBool());
    saveSetup();
    if (m_finder && m_host) m_finder->announce();
}

QVariantMap Table::rules() const
{
    Rules rules = m_match->rules();
    if (m_role == QLatin1String("guest")) {
        const QJsonObject host = m_link ? m_link->state().value(QLatin1String("rules")).toObject() : QJsonObject();
        rules = rulesFrom(host);
        // A host from before "Roll all your 6s first" plays without it
        if (!host.contains(QLatin1String("sixesFirst"))) rules.sixesFirst = false;
    }
    QVariantMap r = toMap(rulesJson(rules));
    r.insert(QStringLiteral("wooden"), m_wooden);
    return r;
}

void Table::playHereOnly()
{
    if (m_role != QLatin1String("setup")) return;
    m_role = QStringLiteral("local");
    const QString why = m_match->start();
    if (!why.isEmpty()) {
        m_role = QStringLiteral("setup");
        setProblem(why);
    }
    emit changed();
}

void Table::openRoom(bool letNearby)
{
    if (m_role != QLatin1String("setup")) return;
    m_letNearby = letNearby;
    QSettings().setValue(QStringLiteral("letNearby"), letNearby);
    if (!m_identityLoaded) {
        const QString why = m_identity.load(dataDir());
        if (!why.isEmpty()) {
            setProblem(tr("Ludo couldn’t make its key for encrypted links: %1").arg(why));
            return;
        }
        m_identityLoaded = true;
    }
    if (m_finder) {
        m_finder->stop();
        delete m_finder;
        m_finder = nullptr;
    }
    m_role = QStringLiteral("host");
    m_host = new Host(m_match, &m_identity, this);
    m_host->setInfo(m_name, m_device);
    m_host->setWords(phoneWords());
    connect(m_host, &Host::visitorsChanged, this, [this] {
        emit visitorsChanged();
        emit doorChanged();
        if (m_finder) m_finder->announce();
    });
    connect(m_host, &Host::asked, this, &Table::asked);
    connect(m_host, &Host::said, this, &Table::reacted);
    connect(m_host, &Host::said, this, &Table::changed);
    applyDoor();
    emit changed();
    emit visitorsChanged();
}

void Table::applyDoor()
{
    if (!m_host) {
        emit doorChanged();
        return;
    }
    const bool over = m_match->phase() == QLatin1String("over");
    if (!m_host->listening() && !over && !m_address.isNull()) {
        const QString why = m_host->open(m_address, kPort);
        if (!why.isEmpty()) setProblem(tr("Ludo couldn’t open port %1: %2").arg(kPort).arg(why));
        else setProblem({});
    }
    if (m_host->listening() && m_letNearby && m_match->phase() == QLatin1String("waiting") && m_host->letting()) {
        if (!m_finder) {
            m_finder = new Finder(this);
            m_finder->setInterface(m_netId.section(u'/', 0, 0));
            m_finder->host([this] { return m_host ? m_host->game() : QJsonObject(); });
        }
    }
    emit doorChanged();
}

void Table::openHere()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    if (!bus.isConnected() || m_netId.isEmpty()) return;
    QDBusMessage call = QDBusMessage::createMethodCall(kSecurity, kSecurityPath, kSecurityIface, QStringLiteral("LudoHere"));
    call << kHereSeconds;
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call, 15000), this);
    const QString net = m_netId;
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, net](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<> reply = *w;
        if (reply.isError()) {
            setProblem(tr("Zirah’s security service didn’t open Ludo’s door: %1").arg(reply.error().message()));
            return;
        }
        m_hereNet = net;
        setProblem({});
        emit doorChanged();
    });
}

void Table::letIn(int visitor, bool yes)
{
    if (m_host) m_host->answer(quint64(visitor), yes);
}

void Table::startGame()
{
    if (m_role != QLatin1String("host")) return;
    const QString why = m_match->start();
    if (!why.isEmpty()) {
        setProblem(why);
        return;
    }
    // Nobody new joins once it's started (those in can always come back)
    if (m_finder) {
        m_finder->stop();
        delete m_finder;
        m_finder = nullptr;
    }
    for (const Visitor &v : m_host->visitors())
        if (v.status == QLatin1String("asking")) m_host->answer(v.id, false);
    int joined = 0;
    for (const Visitor &v : m_host->visitors()) joined += v.status == QLatin1String("in");
    if (joined == 0) shutDoor();   // nobody joined: the door closes now
    emit doorChanged();
}

void Table::stopLetting()
{
    if (!m_host) return;
    m_host->setLetting(false);
    if (m_finder) {
        m_finder->stop();
        delete m_finder;
        m_finder = nullptr;
    }
    // Phones ask again and again (that's how their page hears the game); a
    // Zirah computer keeps its link. With no phones in, the port shuts.
    if (m_host->phonesIn() == 0) shutDoor();
    emit doorChanged();
}

void Table::endGame()
{
    if (m_role == QLatin1String("guest")) {
        leave();
        return;
    }
    m_match->stop();
    closeAll();
    m_role.clear();
    emit changed();
    emit doorChanged();
}

void Table::again()
{
    if (m_role != QLatin1String("host") && m_role != QLatin1String("local")) return;
    const QString why = m_match->again();
    if (!why.isEmpty()) {
        setProblem(why);
        return;
    }
    m_seenDrops.clear();
    if (m_host && m_host->phonesIn() > 0) applyDoor();   // phones need the port to hear the game
    emit changed();
    emit doorChanged();
}

void Table::leave()
{
    if (m_link) {
        m_link->leave();
        m_lastState = m_link->state();
    }
    closeAll();
    m_role.clear();
    emit changed();
    emit joinChanged();
    emit doorChanged();
}

// The port shuts; "Open here for this game" went with it (securityd drops
// it once Ludo stops listening), so the next game asks again
void Table::shutDoor()
{
    if (m_host) m_host->shut();
    m_hereNet.clear();
}

void Table::closeAll()
{
    if (m_finder) {
        m_finder->stop();
        delete m_finder;
        m_finder = nullptr;
    }
    if (m_host) {
        m_host->close();
        delete m_host;
        m_host = nullptr;
    }
    if (m_link) {
        m_link->disconnect(this);
        m_link->deleteLater();
        m_link = nullptr;
    }
    m_hereNet.clear();
}

// ---- playing -------------------------------------------------------------------------

void Table::roll()
{
    const int c = localTurn();
    if (c < 0) return;
    if (m_role == QLatin1String("guest")) m_link->roll();
    else m_match->roll(c);
}

void Table::move(int piece, int roll)
{
    const int c = localTurn();
    if (c < 0) return;
    // (a guest says which state it moved in: the host's may be a move further on)
    if (m_role == QLatin1String("guest")) m_link->move(piece, roll, int(m_link->state().value(QLatin1String("rolls")).toArray().size()));
    else m_match->move(c, piece, roll);
}

void Table::say(const QString &reaction)
{
    if (!isReaction(reaction)) return;
    const QVariantList mine = you();
    if (m_role == QLatin1String("guest") && m_link) m_link->say(reaction);
    else if (m_host && !mine.isEmpty()) m_host->say(mine.first().toInt(), reaction);
    else if (!mine.isEmpty()) emit reacted(mine.first().toInt(), reaction);
}

void Table::handOver(int colour, bool on)
{
    if (m_role == QLatin1String("guest")) {
        if (!on && m_link && localSeat(colour)) m_link->takeBack();
        return;
    }
    m_match->setHanded(colour, on);
}

void Table::waitFor(int colour)
{
    m_seenDrops.insert(colour);
    m_match->setPaused(true);
    emit changed();
}

void Table::keepGoing(int colour)
{
    m_seenDrops.insert(colour);
    m_match->setPaused(false);
    emit changed();
}

void Table::hostChanged()
{
    // A seat that came back can drop off again, with a new banner
    for (int c = 0; c < kColours; ++c)
        if (m_match->seat(c).connected) m_seenDrops.remove(c);
    emit changed();
}

// ---- joining -------------------------------------------------------------------------

void Table::look(bool on)
{
    if (m_host) return;
    if (!on) {
        if (m_finder) {
            m_finder->stop();
            delete m_finder;
            m_finder = nullptr;
        }
        emit gamesChanged();
        return;
    }
    if (!m_finder) {
        m_finder = new Finder(this);
        connect(m_finder, &Finder::gamesChanged, this, &Table::gamesChanged);
    }
    m_finder->look();
    emit gamesChanged();
}

void Table::joinGame(const QString &id)
{
    if (!m_finder || m_host) return;
    for (const FoundGame &g : m_finder->games())
        if (g.id == id) {
            makeLink(g.address, g.port, g.fingerprint);
            return;
        }
}

void Table::makeLink(const QHostAddress &address, quint16 port, const QString &fingerprint)
{
    if (!m_identityLoaded) {
        const QString why = m_identity.load(dataDir());
        if (!why.isEmpty()) {
            setProblem(tr("Ludo couldn’t make its key for encrypted links: %1").arg(why));
            return;
        }
        m_identityLoaded = true;
    }
    if (m_link) {
        m_link->disconnect(this);
        m_link->deleteLater();
    }
    m_link = new Link(&m_identity, this);
    connect(m_link, &Link::changed, this, &Table::linkChanged);
    m_lastLog = 0;
    m_lastSay = 0;
    m_link->connectTo(address, port, fingerprint);
    emit joinChanged();
}

void Table::linkChanged()
{
    if (!m_link) return;
    const QString st = m_link->status();
    if (st == QLatin1String("in") && m_role != QLatin1String("guest")) {
        m_role = QStringLiteral("guest");
        look(false);
    }
    if (m_role == QLatin1String("guest")) {
        const QJsonObject state = m_link->state();
        if (!state.isEmpty()) m_lastState = state;
        // What happened since the last state (sounds, the moves list), and what anyone said
        const QJsonArray log = state.value(QLatin1String("log")).toArray();
        qint64 newest = m_lastLog;
        for (const QJsonValue &v : log) {
            const qint64 t = v.toObject().value(QLatin1String("t")).toInteger();
            if (t > m_lastLog && m_lastLog > 0) emit happened(v.toObject().toVariantMap());
            newest = qMax(newest, t);
        }
        m_lastLog = newest;
        for (const QJsonValue &v : m_link->says()) {
            const QJsonObject s = v.toObject();
            const int n = s.value(QLatin1String("n")).toInt();
            if (n > m_lastSay) {
                m_lastSay = n;
                emit reacted(s.value(QLatin1String("c")).toInt(), s.value(QLatin1String("r")).toString());
            }
        }
        const qint64 started = state.value(QLatin1String("stats")).toObject().value(QLatin1String("started")).toInteger();
        if (state.value(QLatin1String("phase")).toString() == QLatin1String("over") && started != m_recorded
            && state.value(QLatin1String("winner")).toInt(-1) >= 0) {
            m_recorded = started;
            recordScores(state.value(QLatin1String("winner")).toInt());
        }
    }
    emit joinChanged();
    emit changed();
}

QString Table::joinTyped(const QString &text)
{
    const QString t = text.trimmed();
    static const QRegularExpression address(QStringLiteral("^(\\d{1,3}(?:\\.\\d{1,3}){3})(?::(\\d{1,5}))?$"));
    const auto m = address.match(t);
    if (m.hasMatch()) {
        const QHostAddress a(m.captured(1));
        const int port = m.captured(2).isEmpty() ? kPort : m.captured(2).toInt();
        if (a.isNull() || port < 1024 || port > 65535) return tr("That isn’t an address. It looks like 192.168.1.20:8150.");
        // Typed by its address: the certificate it shows now is the one kept to, for this game
        m_joinCode.clear();
        makeLink(a, quint16(port), QString());
        return {};
    }
    static const QRegularExpression word(QStringLiteral("^[A-Za-z]{4}$"));
    if (word.match(t).hasMatch()) {
        const QList<FoundGame> list = m_finder ? m_finder->games() : QList<FoundGame>();
        if (list.size() == 1) {
            m_joinCode = t.toUpper();
            joinGame(list.first().id);
            return {};
        }
        if (list.isEmpty()) return tr("No game nearby has that code word. Type the address the host’s screen shows instead.");
        return tr("Several games are nearby: pick the host’s game in the list.");
    }
    return tr("Type the address the host’s screen shows, like 192.168.1.20:8150, or its code word.");
}

void Table::askSeat(const QString &name, int colour, const QString &code)
{
    if (!m_link) return;
    if (!cleanName(name).isEmpty() && cleanName(name) != m_name) setMyName(name);
    m_link->ask(cleanName(name).isEmpty() ? m_name : name, colour, code.isEmpty() ? m_joinCode : code, m_device);
}

void Table::cancelJoin()
{
    if (m_link) {
        m_link->leave();
        m_link->disconnect(this);
        m_link->deleteLater();
        m_link = nullptr;
    }
    m_joinCode.clear();
    if (m_role == QLatin1String("guest")) m_role.clear();
    emit joinChanged();
    emit changed();
}

// ---- the network ---------------------------------------------------------------------

QHostAddress Table::lanAddress() const
{
    // The interface of the default route, else the first one that's up
    QString iface;
    QFile route(QStringLiteral("/proc/net/route"));
    if (route.open(QIODevice::ReadOnly))
        for (const QByteArray &row : route.readAll().split('\n').mid(1)) {
            const QList<QByteArray> w = row.simplified().split(' ');
            if (w.size() > 2 && w.at(1) == "00000000") {
                iface = QString::fromLatin1(w.at(0));
                break;
            }
        }
    for (const QNetworkInterface &i : QNetworkInterface::allInterfaces()) {
        if (!iface.isEmpty() && i.name() != iface) continue;
        if (!(i.flags() & QNetworkInterface::IsUp) || (i.flags() & QNetworkInterface::IsLoopBack)) continue;
        for (const QNetworkAddressEntry &e : i.addressEntries())
            if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback()) return e.ip();
    }
    return {};
}

void Table::followNetwork()
{
    QDBusConnection bus = QDBusConnection::systemBus();
    const auto fallback = [this] {
        // No security service (a test outside Zirah): ZIRAH_LUDO_ANY_NETWORK=trusted|untrusted
        const QByteArray any = qgetenv("ZIRAH_LUDO_ANY_NETWORK");
        m_securityd = false;
        m_address = lanAddress();
        if (qEnvironmentVariableIsSet("ZIRAH_LUDO_ADDRESS")) m_address = QHostAddress(qEnvironmentVariable("ZIRAH_LUDO_ADDRESS"));
        m_netId = m_address.isNull() ? QString() : QStringLiteral("test");
        m_netName = tr("this network");
        m_trusted = any == "trusted";
        applyDoor();
    };
    if (!bus.isConnected()) {
        fallback();
        return;
    }
    // The network people nearby reach this computer on, internet or not:
    // securityd's Network() is the default route's, and says "none" on a home
    // Wi-Fi with no way out or a hotspot this computer makes, where a game
    // nearby plays as well (0.9.13's check, 31 Dec 2026). The door opens by
    // the same one (src/securityd/localnet.h).
    const QDBusMessage call = QDBusMessage::createMethodCall(kSecurity, kSecurityPath, kSecurityIface, QStringLiteral("LocalNetwork"));
    auto *w = new QDBusPendingCallWatcher(bus.asyncCall(call, 8000), this);
    connect(w, &QDBusPendingCallWatcher::finished, this, [this, fallback](QDBusPendingCallWatcher *w) {
        w->deleteLater();
        const QDBusPendingReply<QString> reply = *w;
        if (reply.isError()) {
            fallback();
            return;
        }
        const QJsonObject net = QJsonDocument::fromJson(reply.value().toUtf8()).object();
        const QString id = net.value(QLatin1String("id")).toString();
        // (its address: one the network gave before one the computer gave itself)
        QHostAddress address;
        if (!id.isEmpty() && id != QLatin1String("none"))
            for (const QNetworkAddressEntry &e : QNetworkInterface::interfaceFromName(id.section(u'/', 0, 0)).addressEntries())
                if (e.ip().protocol() == QAbstractSocket::IPv4Protocol && !e.ip().isLoopback() && (address.isNull() || address.isLinkLocal())) {
                    address = e.ip();
                    if (!address.isLinkLocal()) break;
                }
        m_securityd = true;
        m_netId = id == QLatin1String("none") ? QString() : id;
        m_netName = net.value(QLatin1String("name")).toString();
        m_trusted = net.value(QLatin1String("trusted")).toBool();
        if (m_hereNet != m_netId) m_hereNet.clear();   // opened here: on that network only
        m_address = address;
        if (m_finder) m_finder->setInterface(m_netId.section(u'/', 0, 0));
        applyDoor();
    });
}

// ---- this computer's scoreboard ------------------------------------------------------

void Table::loadScores()
{
    m_scores.clear();
    QFile f(dataDir() + QStringLiteral("/scores.json"));
    if (!f.open(QIODevice::ReadOnly)) return;
    for (const QJsonValue &v : QJsonDocument::fromJson(f.read(1 << 20)).object().value(QLatin1String("players")).toArray()) {
        const QJsonObject o = v.toObject();
        m_scores.append(QVariantMap{{"name", cleanName(o.value(QLatin1String("name")).toString())}, {"computer", o.value(QLatin1String("computer")).toBool()},
                                    {"wins", o.value(QLatin1String("wins")).toInt()}, {"games", o.value(QLatin1String("games")).toInt()}});
    }
}

void Table::recordScores(int winner)
{
    const QVariantMap s = state();
    const QVariantList seats = s.value(QStringLiteral("seats")).toList();
    const bool teams = s.value(QStringLiteral("rules")).toMap().value(QStringLiteral("kind")).toString() == QLatin1String("teams");
    for (int c = 0; c < seats.size(); ++c) {
        const QVariantMap seat = seats.at(c).toMap();
        const QString kind = seat.value(QStringLiteral("kind")).toString();
        if (kind == QLatin1String("empty")) continue;
        const bool computer = kind == QLatin1String("computer");
        const QString name = computer ? QString() : cleanName(seat.value(QStringLiteral("name")).toString());
        if (!computer && name.isEmpty()) continue;
        const bool won = c == winner || (teams && (c + 2) % 4 == winner);
        bool found = false;
        for (QVariant &v : m_scores) {
            QVariantMap e = v.toMap();
            if (e.value(QStringLiteral("computer")).toBool() != computer || (!computer && e.value(QStringLiteral("name")).toString() != name)) continue;
            e.insert(QStringLiteral("games"), e.value(QStringLiteral("games")).toInt() + 1);
            if (won) e.insert(QStringLiteral("wins"), e.value(QStringLiteral("wins")).toInt() + 1);
            v = e;
            found = true;
            break;
        }
        if (!found) m_scores.append(QVariantMap{{"name", name}, {"computer", computer}, {"wins", won ? 1 : 0}, {"games", 1}});
    }
    std::stable_sort(m_scores.begin(), m_scores.end(), [](const QVariant &a, const QVariant &b) {
        return a.toMap().value(QStringLiteral("wins")).toInt() > b.toMap().value(QStringLiteral("wins")).toInt();
    });
    while (m_scores.size() > 40) m_scores.removeLast();
    QJsonArray players;
    for (const QVariant &v : std::as_const(m_scores)) players.append(QJsonObject::fromVariantMap(v.toMap()));
    QDir().mkpath(dataDir());
    QSaveFile f(dataDir() + QStringLiteral("/scores.json"));
    if (f.open(QIODevice::WriteOnly)) {
        f.write(QJsonDocument(QJsonObject{{"players", players}}).toJson());
        f.commit();
    }
    emit scoresChanged();
}

void Table::forgetScores()
{
    m_scores.clear();
    QFile::remove(dataDir() + QStringLiteral("/scores.json"));
    emit scoresChanged();
}

// ---- made-up games for pictures --------------------------------------------------

void Table::demo(const QString &view)
{
    m_demo = view;
    m_name = QStringLiteral("Rehan");
    m_device = QStringLiteral("Living-room PC");
    emit nameChanged();
    newGame();
    m_match->setPace(0);
    m_match->setRules(Rules::classic());
    const auto seat = [](const char *kind, const char *name, const char *via, const char *device, bool filled) {
        Seat s;
        s.kind = QString::fromLatin1(kind);
        s.name = QString::fromUtf8(name);
        s.via = QString::fromLatin1(via);
        s.device = QString::fromUtf8(device);
        s.filled = filled;
        return s;
    };
    const Seat rehan = seat("you", "Rehan", "here", "", false), amira = seat("nearby", "Amira", "zirah", "Zirah laptop", true),
               sam = seat("nearby", "Sam", "phone", "phone", true), cpu = seat("computer", "", "computer", "", false);
    m_match->setSeat(0, rehan);
    m_match->setSeat(3, cpu);
    m_demoDoor = {{"network", "Home Wi-Fi"}, {"trusted", true}, {"here", false}, {"open", true}, {"securityd", true}, {"connected", true},
                  {"listening", true}, {"letting", true}, {"address", "192.168.1.20:8150"}, {"code", "MOSS"},
                  {"url", "http://192.168.1.20:8150/#MOSS"}, {"phones", 1}, {"port", int(kPort)}, {"joined", 2}};
    if (view == QLatin1String("new")) {
        m_match->setSeat(1, seat("nearby", "", "", "", false));
        m_match->setSeat(2, seat("nearby", "", "", "", false));
        m_role = QStringLiteral("setup");
        emit changed();
        return;
    }
    if (view == QLatin1String("room") || view == QLatin1String("rules")) {
        m_match->setSeat(1, amira);
        m_match->setSeat(2, seat("nearby", "", "", "", false));
        m_demoDoor.insert(QStringLiteral("joined"), 1);
        m_demoVisitors = {QVariantMap{{"id", 2}, {"name", "Amira"}, {"colour", 1}, {"via", "zirah"}, {"device", "Zirah laptop"}, {"address", "192.168.1.27"}, {"status", "in"}},
                          QVariantMap{{"id", 3}, {"name", "Sam"}, {"colour", 2}, {"via", "phone"}, {"device", "phone"}, {"address", "192.168.1.34"}, {"status", "asking"}}};
        m_role = QStringLiteral("host");
        emit changed();
        emit doorChanged();
        emit visitorsChanged();
        return;
    }
    if (view == QLatin1String("join")) {
        m_role.clear();
        m_demoGames = {QVariantMap{{"id", "a"}, {"name", "Rehan"}, {"device", "Living-room PC"}, {"kind", "classic"}, {"open", 2}, {"started", false}, {"address", "192.168.1.20"}},
                       QVariantMap{{"id", "b"}, {"name", "Tariq"}, {"device", "Study PC"}, {"kind", "quick"}, {"open", 0}, {"started", true}, {"address", "192.168.1.41"}}};
        m_demoJoin = {{"status", "asking"}, {"host", "Rehan"}, {"you", -1}, {"address", "192.168.1.20:8150"},
                      {"room", QVariantMap{{"name", "Rehan"}, {"rules", toMap(rulesJson(Rules::classic()))},
                                           {"seats", QVariantList{QVariantMap{{"state", "taken"}, {"name", "Rehan"}}, QVariantMap{{"state", "free"}},
                                                                  QVariantMap{{"state", "asked"}}, QVariantMap{{"state", "computer"}}}}}}};
        m_name = QStringLiteral("Amira");
        emit changed();
        emit gamesChanged();
        emit joinChanged();
        emit nameChanged();
        return;
    }
    // A game well under way: everyone played by the computer for a while, with dice we know
    auto seed = std::make_shared<quint32>(12345);
    m_match->setRandom([seed](quint32 n) { *seed = *seed * 1103515245u + 12345u; return (*seed >> 16) % n; });
    for (int c = 0; c < kColours; ++c) m_match->setSeat(c, cpu);
    m_match->start();
    const bool won = view == QLatin1String("won");
    for (int i = 0; i < 4000; ++i) {
        if (m_match->phase() == QLatin1String("over")) break;
        if (!won && i > 260 && m_match->turn() == (view == QLatin1String("drop") ? 2 : 0) && m_match->phase() == QLatin1String("roll")) break;
        m_match->tick();
    }
    m_match->setSeat(0, rehan);
    m_match->setSeat(1, amira);
    m_match->setSeat(2, sam);
    m_match->setSeat(3, cpu);
    m_demoVisitors = {QVariantMap{{"id", 2}, {"name", "Amira"}, {"colour", 1}, {"via", "zirah"}, {"device", "Zirah laptop"}, {"address", "192.168.1.27"}, {"status", "in"}},
                      QVariantMap{{"id", 3}, {"name", "Sam"}, {"colour", 2}, {"via", "phone"}, {"device", "phone"}, {"address", "192.168.1.34"}, {"status", "in"}}};
    if (view == QLatin1String("drop")) m_match->setConnected(2, false);
    if (view == QLatin1String("play")) {
        // Red's turn, a roll that lets two pieces move
        for (quint32 d = 0; d < 6; ++d) {
            Game g = m_match->game();
            if (g.movable(0, int(d) + 1).size() >= 2) {
                m_match->setRandom([d](quint32) { return d; });
                break;
            }
        }
        m_match->roll(0);
    }
    if (view == QLatin1String("sixes")) {
        // Red's turn: a 6, then a 3, and a move with each in either order (Rules::sixesFirst)
        auto rolled = std::make_shared<int>(0);
        m_match->setRandom([rolled](quint32) { return (*rolled)++ == 0 ? 5u : 2u; });
        m_match->roll(0);
        m_match->roll(0);
    }
    if (view == QLatin1String("drop")) {
        m_match->setRandom([](quint32) { return 2u; });
        m_match->tick();   // the computer, for Sam, rolls
    }
    if (won) m_demoDoor.insert(QStringLiteral("listening"), false);
    m_role = QStringLiteral("host");
    emit changed();
    emit doorChanged();
    emit visitorsChanged();
}
