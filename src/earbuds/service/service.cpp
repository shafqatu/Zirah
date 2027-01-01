#include "service.h"
#include "apple.h"
#include "galaxy.h"
#include "plain.h"

#ifndef ZIRAH_EARBUDS_TESTING
#include "../../capture/trust.hpp"
#include "../../common/protectedcaller.h"
#endif

#include <QDBusConnection>
#include <QDBusConnectionInterface>
#include <QDBusReply>
#include <QDateTime>
#include <QDir>
#include <QFile>
#include <QJsonDocument>
#include <QRegularExpression>

#include <unistd.h>

namespace earbuds
{
namespace
{
// Who may ask: the desktop and Control Panel › Bluetooth
[[maybe_unused]] const char *const kOwnPrograms[] = {"/usr/bin/zirah-control-panel", "/usr/bin/zirah-shell"};
const QStringList kShellOnly{QStringLiteral("Cards"), QStringLiteral("Act")};

qint64 now() { return QDateTime::currentMSecsSinceEpoch(); }

// Conversation Awareness: with no report of speaking for this long, the music comes back
// (a "stopped" that never came, or one lost on the way)
int talkWait()
{
#ifdef ZIRAH_EARBUDS_TESTING
    if (const int t = qEnvironmentVariableIntValue("ZIRAH_EARBUDS_TEST_TALK_MS")) return t;
#endif
    return 30 * 1000;
}
QString text(const std::string &s) { return QString::fromUtf8(s.data(), qsizetype(s.size())); }
Bytes keyFrom(const QString &hex) { const QByteArray b = QByteArray::fromHex(hex.toLatin1()); return Bytes(b.begin(), b.end()); }
QString hexOf(const Bytes &b) { return QString::fromLatin1(QByteArray(reinterpret_cast<const char *>(b.data()), qsizetype(b.size())).toHex()); }

QJsonObject charge(const Charge &c) { return {{"level", c.level}, {"charging", c.charging}}; }
const char *place(Place p) { return p == Place::Ear ? "ear" : p == Place::Out ? "out" : p == Place::Case ? "case" : "away"; }
const char *brandWord(Brand b) { return b == Brand::Apple ? "apple" : b == Brand::Samsung ? "samsung" : "other"; }

std::optional<Model> modelOf(const Device &d)
{
    std::vector<std::string> uuids;
    for (const QString &u : d.uuids) uuids.push_back(u.toStdString());
    if (const auto m = recognise(d.modalias.toStdString(), uuids, d.name.toStdString())) return m;
    return anyOther(d.icon.toStdString(), uuids, d.name.toStdString());
}
}

Service::Service(QObject *parent) : QObject(parent)
{
    connect(&m_bluez, &Bluez::changed, this, &Service::sync);
    connect(&m_bluez, &Bluez::advert, this, &Service::advert);
    connect(&m_bluez, &Bluez::serial, this, [this](const QString &path, int fd) {
        for (auto &[address, p] : m_pairs)
            if (p->device.path == path && p->connected && p->channel && !p->channel->isOpen()) { p->channel->take(fd); return; }
        ::close(fd);
    });
    connect(&m_bluez, &Bluez::pressed, this, [this](const QString &what) { m_players.press(what); });
    connect(&m_players, &Players::playingChanged, this, &Service::playingChanged);
    m_changed.setSingleShot(true);
    m_changed.setInterval(60);
    connect(&m_changed, &QTimer::timeout, this, &Service::Changed);
    m_save.setSingleShot(true);
    m_save.setInterval(1500);
    connect(&m_save, &QTimer::timeout, this, [this] { m_store.save(); });
    // Plugged in or not decides how the case is listened for; asked only while it is
    m_power.setInterval(60 * 1000);
    m_power.setTimerType(Qt::VeryCoarseTimer);
    connect(&m_power, &QTimer::timeout, this, &Service::sync);
    // What the AirPods say and are told, for finding faults with real ones (the unit's
    // Environment=ZIRAH_EARBUDS_DEBUG=1; README.md). Never their keys, names or serial numbers
    m_debug = qEnvironmentVariableIntValue("ZIRAH_EARBUDS_DEBUG") > 0;
    m_sound.debug = m_debug;
}

// The pairs go first, while all they may call on their way out is still here: a microphone
// that stops tells the AirPods and says so (tell(), whose timer is a member after m_pairs and
// so gone before it). Out of m_pairs first, so nothing finds a pair half taken apart.
Service::~Service()
{
    std::map<QString, std::unique_ptr<Pair>> pairs;
    pairs.swap(m_pairs);
    pairs.clear();
    m_store.save();
}

QString Service::start()
{
    QDBusConnection bus = QDBusConnection::sessionBus();
    if (!bus.registerObject(QStringLiteral("/org/zirah/Earbuds"), this, QDBusConnection::ExportScriptableSlots | QDBusConnection::ExportScriptableSignals))
        return QStringLiteral("no place on the session bus");
    if (!bus.registerService(QStringLiteral("org.zirah.Earbuds"))) return QStringLiteral("it runs already, or there's no session bus");
    return {};
}

void Service::tell() { if (!m_changed.isActive()) m_changed.start(); }

Service::Pair *Service::pair(const QString &address)
{
    const auto it = m_pairs.find(address.toUpper());
    return it == m_pairs.end() ? nullptr : it->second.get();
}

bool Service::onBattery()
{
    const QDir dir(QStringLiteral("/sys/class/power_supply"));
    bool any = false;
    for (const QString &n : dir.entryList(QDir::Dirs | QDir::NoDotAndDotDot)) {
        const auto read = [&](const char *what) {
            QFile f(dir.filePath(n) + QLatin1Char('/') + QLatin1String(what));
            return f.open(QIODevice::ReadOnly) ? f.read(64).trimmed() : QByteArray();
        };
        const QByteArray type = read("type");
        if (type != "Mains" && type != "USB") continue;
        any = true;
        if (read("online") == "1") return false;
    }
    return any;
}

// ---- Who's there ----------------------------------------------------------------

void Service::sync()
{
    QSet<QString> there;
    bool waiting = false;
    for (const Device &d : m_bluez.devices()) {
        if (!d.paired || d.address.isEmpty()) continue;
        const auto model = modelOf(d);
        if (!model) continue;
        const QString address = d.address.toUpper();
        there.insert(address);
        std::unique_ptr<Pair> &slot = m_pairs[address];
        if (!slot) {
            slot = std::make_unique<Pair>();
            slot->open.setSingleShot(true);
            connect(&slot->open, &QTimer::timeout, this, [this, address] { if (Pair *p = pair(address)) openChannel(*p); });
            slot->talking.setSingleShot(true);
            connect(&slot->talking, &QTimer::timeout, this, [this, address] {
                Pair *p = pair(address);
                if (!p) return;
                qInfo("zirah-earbuds: %s said nothing more about your talking: the music comes back", p->model.key.c_str());
                m_sound.normal(p->device.address);
            });
        }
        Pair &p = *slot;
        const bool before = p.connected;
        p.device = d;
        // (before they're connected the first time, BlueZ doesn't know every service yet)
        if (!p.talk) p.model = *model;
        Known &k = m_store.pair(address);
        k.brand = QLatin1String(brandWord(model->brand));
        k.key = text(model->key);
        k.name = d.name;
        if (k.model.isEmpty() || model->brand != Brand::Apple) k.model = text(model->name);
        m_save.start();
        // Once its services are known: Galaxy Buds say what they are with one of them
        const bool is = d.connected && (d.resolved || before);
        if (is && !before) { p.connected = true; connected(p); }
        else if (!d.connected && before) { p.connected = false; disconnected(p); }
        if (p.model.brand == Brand::Other && p.talk) static_cast<PlainTalk *>(p.talk.get())->battery(d.battery);
        waiting = waiting || (!d.connected && !k.identity.isEmpty());
    }
    for (auto it = m_pairs.begin(); it != m_pairs.end();) {
        if (there.contains(it->first)) { ++it; continue; }
        // Forgotten (here or anywhere else): so does this
        if (m_bluez.present()) { m_store.forget(it->first); for (const char *k : {"case", "line", "out", "low", "elsewhere", "silent", "mic", "nocase"}) dropCards(QLatin1String(k), it->first); }
        it = m_pairs.erase(it);
    }
    m_synced = true;
    const bool thrifty = onBattery();
    m_bluez.listen(waiting, thrifty);
    if (waiting && !m_power.isActive()) m_power.start();
    else if (!waiting) m_power.stop();
    tell();
}

void Service::connected(Pair &p)
{
    const QString address = p.device.address.toUpper();
    p.busy.clear();
    p.tookOff = p.lidOpen = p.elsewhere = p.released = p.owned = false;
    p.source.clear();
    p.sourceKind = 0;
    p.wear = WearRule();
    p.worn = -1;
    dropCards(QStringLiteral("case"), address);
    dropCards(QStringLiteral("silent"), address);
    if (!p.device.trusted) m_bluez.trust(p.device.path);       // so they may come back by themselves
    switch (p.model.brand) {
    case Brand::Apple: p.talk = std::make_unique<AppleTalk>(p.model); break;
    case Brand::Samsung: p.talk = std::make_unique<GalaxyTalk>(p.model); break;
    default: p.talk = std::make_unique<PlainTalk>(p.model); break;
    }
    Pair *at = &p;
    p.talk->changed = [this, at] { changed(*at); };
    p.talk->event = [this, at](const Event &e) { heard(*at, e); };
    p.talk->audio = [at](View piece) { if (at->mic) at->mic->sound(piece); };
    if (p.model.brand == Brand::Other) {
        static_cast<PlainTalk *>(p.talk.get())->battery(p.device.battery);
        p.talk->start();
        return;
    }
    p.channel = std::make_unique<Channel>();
    Channel *c = p.channel.get();
    const bool apple = p.model.brand == Brand::Apple, debug = m_debug && apple;
    p.talk->send = [c, at, debug](Bytes b) {
        if (debug) qInfo("zirah-earbuds: to %s: %s", at->model.key.c_str(), AppleTalk::shown(b).c_str());
        c->send(b);
    };
    // (the channel goes with the talk, so a wake-up for one that's gone never comes)
    p.talk->wake = [c, at](int ms, int what) { QTimer::singleShot(ms, c, [at, what] { if (at->talk) at->talk->woken(what); }); };
    connect(c, &Channel::received, this, [at, debug](const std::vector<uint8_t> &b) {
        if (debug) qInfo("zirah-earbuds: from %s: %s", at->model.key.c_str(), AppleTalk::shown(b).c_str());
        if (at->talk) at->talk->feed(b);
    });
    connect(c, &Channel::opened, this, [at] { if (at->talk) at->talk->start(); });
    connect(c, &Channel::closed, this, [at](const QString &why) {
        if (!at->connected) return;
        const int wait = at->tries.next();
        qInfo("zirah-earbuds: the line to %s closed (%s)%s", at->model.key.c_str(), qPrintable(why), wait < 0 ? "" : "; trying again");
        if (wait >= 0) at->open.start(wait * 1000);
    });
    // They finish their own start first
    p.tries.lost(false);
    p.open.start(800);
}

void Service::openChannel(Pair &p)
{
    if (!p.connected || !p.channel || p.channel->isOpen()) return;
    if (p.model.brand == Brand::Apple) { p.channel->openApple(p.device.address, AppleTalk::kPsm); return; }
    Pair *at = &p;
    const QString address = p.device.address;
    m_bluez.openSerial(p.device.path, QString::fromStdString(p.model.service), [this, address, at](const QString &error) {
        if (error.isEmpty() || pair(address) != at || !at->connected || (at->channel && at->channel->isOpen())) return;
        const int wait = at->tries.next();
        qInfo("zirah-earbuds: no line to %s (%s)%s", at->model.key.c_str(), qPrintable(error), wait < 0 ? "" : "; trying again");
        if (wait >= 0) at->open.start(wait * 1000);
    });
}

void Service::disconnected(Pair &p)
{
    const QString address = p.device.address.toUpper();
    p.open.stop();
    p.talking.stop();
    p.busy.clear();
    if (p.talk && p.talk->state().ready) m_store.pair(address).lastHere = now() / 1000;
    // (their sound may be gone already: then the volume comes back when they're here again)
    m_sound.normal(p.device.address);
    p.mic.reset();
    p.channel.reset();
    p.talk.reset();
    p.asked = false;
    for (const char *k : {"line", "out", "low", "elsewhere", "mic"}) dropCards(QLatin1String(k), address);
    m_save.start();
}

// They answered: what they don't remember (or don't report) goes to them again
void Service::ready(Pair &p)
{
    const QString address = p.device.address.toUpper();
    Known &k = m_store.pair(address);
    p.readyAt = now();
    p.tries.connected();
    if (k.micSide >= 0) p.talk->set("micSide", k.micSide);
    if (p.model.brand == Brand::Apple) {
        if (k.cycle > 0) p.talk->set("cycle", k.cycle);
        if (k.holdLeft == int(Hold::Ask)) p.talk->set("holdLeft", k.holdLeft);
        if (k.holdRight == int(Hold::Ask)) p.talk->set("holdRight", k.holdRight);
        if (p.talk->state().set.micSide < 0) p.talk->set("micSide", 0);
    }
    k.lastHere = now() / 1000;
    // Quieter for a conversation when they went away: as loud as before again
    m_sound.normal(p.device.address);
    microphone(p);
    if (!p.asked) card(QStringLiteral("line"), p);
    p.asked = false;
    m_save.start();
}

void Service::changed(Pair &p)
{
    if (!p.talk) return;
    const State &s = p.talk->state();
    const QString address = p.device.address.toUpper();
    Known &k = m_store.pair(address);
    if (!s.model.empty() && p.model.brand != Brand::Other) k.model = text(s.model);
    if (!s.number.empty()) k.number = text(s.number);
    if (!s.firmware.empty()) k.firmware = text(s.firmware);
    if (s.box.known()) {
        if (k.box != s.box.level || now() / 1000 - k.boxAt > 60) m_save.start();
        k.box = s.box.level;
        k.boxAt = now() / 1000;
    }
    wearing(p);
    const bool charging = s.one.known() ? s.one.charging : (s.left.charging && s.right.charging);
    if (p.low.level(s.lowest(), charging, p.mic && p.mic->state() == Mic::Running)) {
        const bool left = !s.one.known() && s.left.known() && s.left.level == s.lowest();
        card(QStringLiteral("low"), p, {{"side", s.one.known() ? "both" : left ? "left" : "right"}, {"level", s.lowest()}, {"other", s.one.known() ? -1 : left ? s.right.level : s.left.level},
                                        {"box", s.can.caseBattery}});
    }
    if (charging || s.lowest() >= LowRule::kAgain) dropCards(QStringLiteral("low"), address);
    if (p.mic) p.mic->worn(s.worn() > 0);
    else if (p.talk->state().ready) microphone(p);              // (the model came only now)
    tell();
}

// ---- A bud comes out, a bud goes in -----------------------------------------------

void Service::wearing(Pair &p)
{
    const State &s = p.talk->state();
    if (!s.can.ears || (s.atLeft == Place::Away && s.atRight == Place::Away)) return;
    const QString address = p.device.address.toUpper();
    const int worn = s.worn();
    if (worn == p.worn) return;
    p.worn = worn;
    const bool left = s.atLeft == Place::Ear;
    const bool playing = m_players.playing();
    const QString title = m_players.title();
    // Only what plays through them is paused: their place in the sound is asked
    // when it matters, not kept
    Pair *at = &p;
    const bool want = m_store.pair(address).pause;
    if (playing && want) {
        m_sound.isHere(p.device.address, [this, at, address, left, title](bool here) {
            if (pair(address) != at || !at->talk) return;
            // (as it is by now: two quick changes are one)
            const WearRule::Do d = at->wear.worn(at->talk->state().worn(), at->talk->state().can.headset, here && m_players.playing(), here);
            if (d == WearRule::Pause) {
                m_players.pause();
                QTimer::singleShot(3000, this, [this, at, address] { if (pair(address) == at) at->wear.settled(); });
                card(QStringLiteral("out"), *at, {{"side", left ? "right" : "left"}, {"title", title}});
            } else if (d == WearRule::PauseAndLeave) {
                m_players.pause();
                QTimer::singleShot(3000, this, [this, at, address] { if (pair(address) == at) at->wear.settled(); });
                dropCards(QStringLiteral("out"), address);
                m_sound.leave(at->device.address);
            }
        });
        return;
    }
    const WearRule::Do d = p.wear.worn(worn, s.can.headset, false, want);
    if (d == WearRule::Resume) {
        dropCards(QStringLiteral("out"), address);
        if (s.can.headset) m_sound.comeBack(p.device.address);
        m_players.resume();
        QTimer::singleShot(3000, this, [this, at, address] { if (pair(address) == at) at->wear.settled(); });
    } else if (d == WearRule::PauseAndLeave) {
        dropCards(QStringLiteral("out"), address);
        m_sound.leave(p.device.address);
    } else if (d == WearRule::Return) {
        m_sound.comeBack(p.device.address);
    }
}

void Service::playingChanged(bool playing)
{
    m_bluez.playing(playing);
    for (auto &[address, p] : m_pairs) {
        p->wear.playingChanged(playing);
        if (!p->wear.paused()) dropCards(QStringLiteral("out"), address);
        if (playing) mayTakeOver(*p);
    }
}

// ---- What they say -----------------------------------------------------------------

void Service::heard(Pair &p, const Event &e)
{
    const QString address = p.device.address.toUpper();
    switch (e.kind) {
    case Event::Ready: ready(p); break;
    case Event::HeldForAsk: emit Held(); break;
    case Event::TalkStarted:
        if (m_debug) qInfo("zirah-earbuds: %s: you talk (%d)", p.model.key.c_str(), e.value);
        m_sound.quieter(p.device.address);
        p.talking.start(talkWait());
        break;
    case Event::TalkEnded:
        if (m_debug) qInfo("zirah-earbuds: %s: you stopped talking (%d)", p.model.key.c_str(), e.value);
        p.talking.stop();
        m_sound.normal(p.device.address);
        break;
    case Event::MicRunning: case Event::MicStopped: break;       // (the sound itself says so)
    case Event::Keys: {
        auto *t = static_cast<AppleTalk *>(p.talk.get());
        Known &k = m_store.pair(address);
        k.identity = hexOf(t->identityKey());
        k.advert = hexOf(t->advertKey());
        m_save.start();
        break;
    }
    case Event::Source: {
        const QString who = text(e.text);
        p.source = who;
        p.sourceKind = e.value;
        const bool other = e.value > 0 && who != m_bluez.address();
        if (!other) { dropCards(QStringLiteral("elsewhere"), address); if (e.value == 2) p.released = false; }
        tell();
        break;
    }
    case Event::OwnerElsewhere: if (p.owned && now() - p.readyAt > 3000) giveUp(p); break;
    case Event::OwnerHere: p.owned = true; break;
    case Event::GiveUp: break;            // (another Apple device asks for them: that's between it and them)
    case Event::Devices: tell(); break;
    }
}

// ---- The microphone ------------------------------------------------------------------

// The AirPods' own microphone (AAC-ELD, music stays in stereo) only with the "aac"
// add-on: its Fraunhofer library is what reads their voice, and nothing in the image
// itself does (the legal check of 21 Dec 2026). The add-on comes in at a restart.
bool Service::aac() const
{
#ifdef ZIRAH_EARBUDS_TESTING
    if (const QByteArray t = qgetenv("ZIRAH_EARBUDS_TEST_AAC"); !t.isEmpty()) return t != "0";
#endif
    return QFile::exists(QStringLiteral(ZIRAH_AAC_LIBRARY));
}

void Service::microphone(Pair &p)
{
    const QString address = p.device.address.toUpper();
    const bool want = p.talk && p.talk->state().ready && p.talk->state().can.stereoMic > 0 && aac() && !m_store.pair(address).headsetMode && !p.tookOff;
    if (!want) { if (p.mic) { p.mic.reset(); tell(); } return; }
    if (p.mic) return;
    p.mic = std::make_unique<Mic>();
    Pair *at = &p;
    connect(p.mic.get(), &Mic::ask, this, [at](bool on) { if (at->talk) at->talk->mic(on); });
    connect(p.mic.get(), &Mic::stateChanged, this, &Service::tell);
    connect(p.mic.get(), &Mic::rested, this, [this, at] { m_sound.reopen(at->device.address); });
    connect(p.mic.get(), &Mic::failed, this, [this, at, address] {
        // Its microphone goes, so the app moves to the ordinary one; not from inside its own signal
        QTimer::singleShot(0, this, [this, at, address] {
            if (pair(address) != at) return;
            at->tookOff = true;
            at->mic.reset();
            card(QStringLiteral("mic"), *at);
            tell();
        });
    });
    p.mic->start(p.device.name);
    p.mic->worn(p.talk->state().worn() > 0);
}

// ---- The case opens --------------------------------------------------------------------

void Service::advert(const QString &from, const QByteArray &data)
{
    const auto a = readAdvert(View(reinterpret_cast<const uint8_t *>(data.constData()), size_t(data.size())));
    if (!a || a->pairing) return;
    // Whose are they? Only a pair that gave this computer its key is known, and only by it
    for (auto &[address, p] : m_pairs) {
        const Known &k = m_store.pair(address);
        if (k.identity.isEmpty() || !isFrom(from.toStdString(), keyFrom(k.identity))) continue;
        if (const auto c = openAdvert(*a, keyFrom(k.advert), p->model.can.headset)) {
            const auto keep = [](Charge &to, const Charge &c) { if (c.known()) to = c; };
            keep(p->seen.left, c->left); keep(p->seen.right, c->right); keep(p->seen.box, c->box); keep(p->seen.one, c->one);
            if (c->box.known()) { Known &m = m_store.pair(address); m.box = c->box.level; m.boxAt = now() / 1000; m_save.start(); }
        }
        const bool elsewhere = a->busy == Advert::Music || a->busy == Advert::Call;
        p->elsewhere = elsewhere;
        const LidRule::Do d = p->lid.seen(a->lid == Advert::Open, a->lid != Advert::Unknown, a->lidCount, p->connected, k.bySelf, elsewhere, now());
        if (d == LidRule::Card) { p->lidOpen = true; card(QStringLiteral("case"), *p); }
        else if (d == LidRule::Connect) { p->lidOpen = true; connectPair(*p, false); }
        else if (d == LidRule::Hide) { p->lidOpen = false; dropCards(QStringLiteral("case"), address); }
        else if (p->lidOpen) {
            for (Card &c : m_cards) if (c.kind == QLatin1String("case") && c.address == address) { emit Cards(); break; }       // (fresher charges)
        }
        tell();
        return;
    }
}

void Service::connectPair(Pair &p, bool asked)
{
    if (p.connected || !p.busy.isEmpty()) return;
    const QString address = p.device.address.toUpper();
    p.asked = asked;
    p.busy = QStringLiteral("connecting");
    dropCards(QStringLiteral("silent"), address);
    tell();
    Pair *at = &p;
    m_bluez.connectDevice(p.device.path, [this, at, address, asked](const QString &error) {
        if (pair(address) != at) return;
        at->busy.clear();
        if (error.isEmpty() || error.endsWith(QLatin1String("AlreadyConnected"))) {
            if (asked) m_sound.choose(at->device.address);
        } else if (asked) {
            qInfo("zirah-earbuds: they didn't connect: %s", qPrintable(error));
            card(at->elsewhere ? QStringLiteral("elsewhere") : QStringLiteral("silent"), *at, at->elsewhere ? QJsonObject{{"host", QString()}} : QJsonObject());
        }
        tell();
    });
}

// ---- When they play on another device ------------------------------------------------
// (This computer never joins Apple's own switching between devices: the legal check of
// 21 Dec 2026. The person moves them by hand.)

QString Service::otherName(const QString &address) const
{
    for (const Device &d : m_bluez.devices()) if (d.address.compare(address, Qt::CaseInsensitive) == 0 && d.paired) return d.name;
    return {};
}

// Something started playing here while they play on another device: say so
void Service::mayTakeOver(Pair &p)
{
    if (!p.connected || !p.talk) return;
    if (p.sourceKind > 0 && p.source != m_bluez.address()) card(QStringLiteral("elsewhere"), p, {{"host", otherName(p.source)}, {"call", p.sourceKind == 1}});
}

// They told us they belong to another device now (a call on the iPhone took them): the music pauses here
void Service::giveUp(Pair &p)
{
    if (p.released) return;
    p.released = true;
    p.owned = false;
    m_players.pause();
    m_sound.leave(p.device.address);
    tell();
}

// ---- The cards --------------------------------------------------------------------------

QString Service::card(const QString &kind, const Pair &p, const QJsonObject &data)
{
    const QString address = p.device.address.toUpper();
    dropCards(kind, address);
    const QString id = QString::number(++m_nextCard);
    m_cards.prepend({id, kind, address, data});
    while (m_cards.size() > 12) m_cards.removeLast();
    emit Cards();
    return id;
}

void Service::dropCards(const QString &kind, const QString &address)
{
    if (m_cards.removeIf([&](const Card &c) { return c.kind == kind && c.address == address; })) emit Cards();
}

// ---- On the bus -------------------------------------------------------------------------

QJsonObject Service::describe(Pair &p)
{
    const QString address = p.device.address.toUpper();
    const Known &k = m_store.pair(address);
    const bool on = p.connected && p.talk;
    State s = on ? p.talk->state() : State();
    if (!on) s.can = p.model.can;
    const Can &c = s.can;
    const Set &v = s.set;
    const Charges &seen = p.seen;
    const bool lid = !on && p.lidOpen;
    QJsonObject can{{"headset", c.headset}, {"caseBattery", c.caseBattery}, {"ears", c.ears}, {"noise", c.noise}, {"cancel", c.cancel}, {"open", c.open}, {"adaptive", c.adaptive},
                    {"level", c.level}, {"ambientMax", c.ambientMax}, {"strength", c.strength}, {"conversation", c.conversation}, {"personal", c.personal}, {"tone", c.tone},
                    {"sleep", c.sleep}, {"hold", c.hold}, {"ask", c.ask}, {"holdVolume", c.holdVolume}, {"cycle", c.cycle}, {"cyclePair", c.cyclePair}, {"speeds", c.speeds},
                    {"swipe", c.swipe}, {"touchLock", c.touchLock}, {"equalizer", c.equalizer}, {"micSide", c.micSide}, {"headsetMic", c.headsetMic}, {"stereoMic", c.stereoMic},
                    {"switching", c.switching}, {"seamless", c.seamless}, {"find", c.find}};
    QJsonObject set{{"noise", int(v.noise)}, {"level", v.level}, {"ambient", v.ambient}, {"strength", v.strength}, {"conversation", v.conversation}, {"personal", v.personal},
                    {"tone", v.tone}, {"sleep", v.sleep}, {"holdLeft", int(v.holdLeft)}, {"holdRight", int(v.holdRight)}, {"cycle", v.cycle}, {"press", v.press}, {"holdTime", v.holdTime},
                    {"swipe", v.swipe}, {"touch", v.touch}, {"equalizer", v.equalizer}, {"micSide", v.micSide}, {"oneBud", v.oneBud}, {"seamless", v.seamless}};
    const Charge box = s.box.known() ? s.box : lid && seen.box.known() ? seen.box : Charge{k.box, false};
    static const char *const kMic[] = {"off", "waiting", "starting", "running", "failed"};
    QJsonObject o{{"address", address},
                  {"path", p.device.path},
                  {"name", p.device.name},
                  {"brand", brandWord(p.model.brand)},
                  {"key", text(p.model.key)},
                  {"family", text(p.model.family)},
                  {"shape", text(p.model.shape)},
                  {"model", p.model.brand == Brand::Other ? QString() : k.model},
                  {"number", k.number},
                  {"firmware", k.firmware},
                  {"connected", p.connected},
                  {"ready", on && s.ready},
                  {"busy", p.busy},
                  {"can", can},
                  {"set", set},
                  {"left", charge(lid ? seen.left : s.left)},
                  {"right", charge(lid ? seen.right : s.right)},
                  {"one", charge(lid ? seen.one : s.one)},
                  {"box", charge(box)},
                  {"boxAt", s.box.known() && on ? 0.0 : double(k.boxAt)},
                  {"lowest", s.lowest()},
                  {"atLeft", place(s.atLeft)},
                  {"atRight", place(s.atRight)},
                  {"worn", s.worn()},
                  {"lidOpen", p.lidOpen},
                  {"lastHere", double(k.lastHere)},
                  {"bySelf", k.bySelf},
                  {"pause", k.pause},
                  {"headsetMode", k.headsetMode || p.tookOff || c.stereoMic == 0 || !aac()},
                  {"needsAac", c.stereoMic > 0 && !aac()},
                  {"micFailed", p.tookOff},
                  {"mic", p.mic ? kMic[p.mic->state()] : "off"},
                  {"serials", on && (!s.serials[0].empty() || !s.serials[1].empty())}};
    if (on && p.sourceKind > 0 && p.source != m_bluez.address()) o.insert(QStringLiteral("elsewhere"), QJsonObject{{"name", otherName(p.source)}, {"call", p.sourceKind == 1}});
    return o;
}

bool Service::change(Pair &p, const QString &key, int v, QString *error)
{
    Known &k = m_store.pair(p.device.address.toUpper());
    const auto flag = [&](bool &f) { f = v != 0; m_save.start(); tell(); return true; };
    if (key == QLatin1String("pause")) return flag(k.pause);
    if (key == QLatin1String("bySelf")) {
        flag(k.bySelf);
        // Said once, where the chip can't listen for the case on its own
        if (k.bySelf && !k.hintedCase && p.model.brand == Brand::Apple && m_bluez.listening() == Bluez::Listening::Cannot) { k.hintedCase = true; card(QStringLiteral("nocase"), p); }
        return true;
    }
    if (key == QLatin1String("headsetMode")) {
        flag(k.headsetMode);
        p.tookOff = false;
        microphone(p);
        return true;
    }
    if (!p.talk || !p.talk->state().ready) { *error = QStringLiteral("They aren’t connected."); return false; }
    if (!p.talk->set(key.toStdString(), v)) { *error = QStringLiteral("They can’t do that."); return false; }
    if (key == QLatin1String("micSide")) k.micSide = v;
    else if (key == QLatin1String("cycle")) k.cycle = v;
    else if (key == QLatin1String("holdLeft")) k.holdLeft = v;
    else if (key == QLatin1String("holdRight")) k.holdRight = v;
    m_save.start();
    return true;
}

QJsonValue Service::answer(const QString &method, const QJsonArray &a, bool shell, QString *error)
{
    if (method == QLatin1String("Status")) {
        QJsonArray pairs;
        for (auto &[address, p] : m_pairs) pairs.append(describe(*p));
        static const char *const kListening[] = {"off", "chip", "software", "cannot"};
        return QJsonObject{{"present", m_bluez.present()}, {"powered", m_bluez.powered()}, {"aac", aac()}, {"ready", m_synced},
                           {"listening", kListening[int(m_bluez.listening())]}, {"pairs", pairs}};
    }
    if (method == QLatin1String("Cards")) {
        QJsonArray l;
        for (const Card &c : std::as_const(m_cards)) {
            Pair *p = pair(c.address);
            if (!p) continue;
            QJsonObject o = c.data;
            o.insert(QStringLiteral("id"), c.id);
            o.insert(QStringLiteral("kind"), c.kind);
            o.insert(QStringLiteral("pair"), describe(*p));
            l.append(o);
        }
        return l;
    }
    if (method == QLatin1String("Act") && shell) {
        // A card's button: its id, what was pressed, and the case card's switch
        const QString id = a.at(0).toString(), what = a.at(1).toString();
        for (const Card &c : std::as_const(m_cards)) {
            if (c.id != id) continue;
            const Card card = c;
            Pair *p = pair(card.address);
            if (!p) return false;
            dropCards(card.kind, card.address);
            if (card.kind == QLatin1String("case")) {
                if (what == QLatin1String("connect")) {
                    if (a.size() > 2) { QString e; change(*p, QStringLiteral("bySelf"), a.at(2).toBool() ? 1 : 0, &e); }
                    connectPair(*p, true);
                } else p->lid.dismissed();
            } else if (card.kind == QLatin1String("out") && what == QLatin1String("anyway")) {
                p->wear.playAnyway();
                m_players.resume();
            } else if (card.kind == QLatin1String("silent") && what == QLatin1String("again")) connectPair(*p, true);
            return true;
        }
        return false;
    }
    // Everything else is about one pair
    Pair *p = pair(a.at(0).toString());
    if (!p) { *error = QStringLiteral("Those aren’t paired with this computer."); return {}; }
    if (method == QLatin1String("Set")) {
        static const QRegularExpression word(QStringLiteral("^[a-zA-Z]{1,20}$"));
        if (!word.match(a.at(1).toString()).hasMatch() || !a.at(2).isDouble()) { *error = QStringLiteral("Not a setting."); return {}; }
        return change(*p, a.at(1).toString(), a.at(2).toInt(), error);
    }
    if (method == QLatin1String("Connect")) { connectPair(*p, true); return true; }
    if (method == QLatin1String("Disconnect")) {
        p->busy = QStringLiteral("disconnecting");
        Pair *at = p;
        const QString address = p->device.address;
        m_bluez.disconnectDevice(p->device.path, [this, at, address](const QString &) { if (pair(address) == at) { at->busy.clear(); tell(); } });
        tell();
        return true;
    }
    if (method == QLatin1String("Rename")) {
        const QString name = a.at(1).toString().simplified();
        if (name.isEmpty() || name.toUtf8().size() > 60) { *error = QStringLiteral("A name has 1 to 60 letters."); return {}; }
        // AirPods keep their name themselves; for the others it's this computer's name for them
        if (p->talk && p->talk->state().can.rename) p->talk->rename(name.toStdString());
        m_bluez.rename(p->device.path, name);
        return true;
    }
    if (method == QLatin1String("Forget")) { m_bluez.forget(p->device.path); return true; }
    if (method == QLatin1String("Beep")) {
        if (!p->talk || !p->talk->beep(a.at(1).toBool())) { *error = QStringLiteral("Take them out of your ears first."); return {}; }
        return true;
    }
    if (method == QLatin1String("Serials")) {
        QJsonArray l;
        if (p->talk) {
            if (p->model.brand == Brand::Samsung && p->talk->state().serials[1].empty()) static_cast<GalaxyTalk *>(p->talk.get())->askSerials();
            for (const std::string &s : p->talk->state().serials) l.append(text(s));
        }
        return l;
    }
    *error = QStringLiteral("No such call.");
    return {};
}

QString Service::who()
{
#ifdef ZIRAH_EARBUDS_TESTING
    return qEnvironmentVariable("ZIRAH_EARBUDS_TEST_CALLER", QStringLiteral("shell"));
#else
    if (!calledFromDBus()) return {};
    QDBusConnectionInterface *bus = connection().interface();
    // One answer from the bus for every check below (nobody when it can't say)
    const zirah::BusCaller caller = bus ? zirah::busCaller(connection(), message()) : zirah::BusCaller();
    if (!caller.known()) return {};
    // The shell can't be told by its file (the kernel protects it): by the group it keeps
    const QDBusReply<QString> owner = bus->serviceOwner(QStringLiteral("org.zirah.Shell"));
    const bool protectedShell = zirah::callerIsProtected(caller, zirah_trust::protected_program::shell);
    if (owner.isValid() && owner.value() == message().service() && protectedShell) return QStringLiteral("shell");
    if (protectedShell) return QStringLiteral("own");
    for (const char *program : kOwnPrograms) {
        if (!zirah_trust::runs(pid_t(caller.pid), program)) continue;
        const std::string why = zirah_trust::distrust(pid_t(caller.pid), program);
        if (why.empty()) return QStringLiteral("own");
        qWarning("zirah-earbuds: not trusting %s (pid %u): it %s", program, caller.pid, why.c_str());
        return {};
    }
    return {};
#endif
}

QString Service::Call(const QString &method, const QString &args)
{
    const QString caller = who();
    if (caller.isEmpty() || (kShellOnly.contains(method) && caller != QLatin1String("shell"))) {
        sendErrorReply(QDBusError::AccessDenied, QStringLiteral("Only Zirah’s own desktop and Control Panel can do that."));
        return {};
    }
    if (method.size() > 40 || args.size() > 4096) { sendErrorReply(QDBusError::InvalidArgs, QStringLiteral("Too long.")); return {}; }
    QString error;
    const QJsonValue v = answer(method, QJsonDocument::fromJson(args.toUtf8()).array(), caller == QLatin1String("shell"), &error);
    if (!error.isEmpty()) { sendErrorReply(QDBusError::Failed, error); return {}; }
    if (v.isObject()) return QString::fromUtf8(QJsonDocument(v.toObject()).toJson(QJsonDocument::Compact));
    if (v.isArray()) return QString::fromUtf8(QJsonDocument(v.toArray()).toJson(QJsonDocument::Compact));
    return v.toVariant().toString();
}
}
