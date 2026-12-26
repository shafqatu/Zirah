// The whole service against pretend earbuds: BlueZ, a music app, PipeWire's
// programs, AirPods, Galaxy Buds and headphones of no particular make, all
// played by this program on a private bus (dbus-run-session).
#include "channel.h"
#include "galaxy.h"
#include "service.h"

#include <QCoreApplication>
#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusMetaType>
#include <QDBusObjectPath>
#include <QDBusPendingCallWatcher>
#include <QDBusReply>
#include <QDBusUnixFileDescriptor>
#include <QDBusVirtualObject>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QJsonDocument>
#include <QSocketNotifier>
#include <QTemporaryDir>

#include <openssl/evp.h>

#include <cstdio>
#include <fcntl.h>
#include <sys/socket.h>
#include <unistd.h>

using namespace earbuds;
using Interfaces = QMap<QString, QVariantMap>;
using Managed = QMap<QDBusObjectPath, Interfaces>;
Q_DECLARE_METATYPE(Interfaces)
Q_DECLARE_METATYPE(Managed)

static int failed = 0, passed = 0;
#define CHECK(x) do { if (x) ++passed; else { ++failed; std::printf("FAIL line %d  %s\n", __LINE__, #x); std::fflush(stdout); } } while (0)

static void spin(int ms) { QElapsedTimer t; t.start(); while (t.elapsed() < ms) { QCoreApplication::processEvents(QEventLoop::AllEvents, 10); QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete); } }
template<class F> static bool until(F f, int ms = 4000)
{
    QElapsedTimer t;
    t.start();
    while (t.elapsed() < ms) { if (f()) return true; spin(10); }
    return f();
}
static Bytes hex(const char *s) { const QByteArray b = QByteArray::fromHex(QByteArray(s).replace(' ', "")); return Bytes(b.begin(), b.end()); }

// ---- Earbuds at the other end of a line --------------------------------------------

struct Line {
    int theirs = -1;
    std::vector<Bytes> got;
    QSocketNotifier *in = nullptr;
    std::function<void(const Bytes &)> react;
    int make(bool stream)
    {
        int two[2];
#ifdef __linux__
        const int kind = stream ? SOCK_STREAM : SOCK_SEQPACKET;
#else
        const int kind = stream ? SOCK_STREAM : SOCK_DGRAM;
#endif
        if (::socketpair(AF_UNIX, kind, 0, two) != 0) return -1;
        hangUp();
        theirs = two[1];
        ::fcntl(theirs, F_SETFL, O_NONBLOCK);
        in = new QSocketNotifier(theirs, QSocketNotifier::Read);
        QObject::connect(in, &QSocketNotifier::activated, in, [this] {
            uint8_t b[4096];
            ssize_t n;
            while ((n = ::recv(theirs, b, sizeof b, 0)) > 0) { got.emplace_back(b, b + n); if (react) react(got.back()); }
            if (n == 0) in->setEnabled(false);
        });
        return two[0];
    }
    void say(const Bytes &b) { if (theirs >= 0) (void)!::send(theirs, b.data(), b.size(), 0); }
    void hangUp() { delete in; in = nullptr; if (theirs >= 0) ::close(theirs); theirs = -1; }
    bool has(const Bytes &b) const { return std::find(got.begin(), got.end(), b) != got.end(); }
    int count(const Bytes &b) const { return int(std::count(got.begin(), got.end(), b)); }
};

static Line pods, buds;
static bool podsAnswer = true;
static bool podsNoAdaptive = false;           // as AirPods that don't take Adaptive: they answer with the mode they stay in
static const Bytes kMicStart = hex("04000400580000000900000182000000049600"), kMicStop = hex("040004005800000002000301");

static int openPods(const QString &)
{
    if (!podsAnswer) return -1;
    const int fd = pods.make(false);
    pods.react = [](const Bytes &b) {
        if (b.size() == 16 && b[0] == 0) pods.say(hex("01000400000001000200000000000000"));
        else if (b[4] == 0x4d) { pods.say(hex("040004002b00d700")); for (const char *r : {"040004000900 0d 02000000", "040004000900 28 01000000", "040004000900 39 00000000"}) pods.say(hex(r)); }
        // A new mode: they say the one they're in now, as real ones do
        else if (b.size() == 11 && b[4] == 0x09 && b[6] == 0x0d) { Bytes r = b; if (podsNoAdaptive && b[7] == 4) r[7] = 2; pods.say(r); }
    };
    return fd;
}

// ---- BlueZ, as far as the service looks ---------------------------------------------

class FakeBluez : public QDBusVirtualObject
{
  public:
    Managed objects;
    QStringList calls;
    QDBusConnection bus;
    QString client;                 // the service's own name on the bus
    bool connectFails = false;
    explicit FakeBluez(const QDBusConnection &b) : bus(b) {}
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &c) override
    {
        const QString what = m.member();
        if (m.interface() == QLatin1String("org.freedesktop.DBus.ObjectManager")) { client = m.service(); c.send(m.createReply(QVariant::fromValue(objects))); return true; }
        QString line = what;
        for (const QVariant &a : m.arguments()) if (a.userType() == QMetaType::QString) line += QLatin1Char(' ') + a.toString();
        calls << m.path().section(QLatin1Char('/'), -1) + QLatin1Char(' ') + line;
        if (what == QLatin1String("Connect") && connectFails) { c.send(m.createErrorReply(QStringLiteral("org.bluez.Error.Failed"), QStringLiteral("br-connection-page-timeout"))); return true; }
        c.send(m.createReply());
        if (what == QLatin1String("ConnectProfile") && m.arguments().first().toString().startsWith(QLatin1String("2e73a4ad"))) {
            QDBusMessage n = QDBusMessage::createMethodCall(client, QStringLiteral("/org/zirah/earbuds/serial0"), QStringLiteral("org.bluez.Profile1"), QStringLiteral("NewConnection"));
            const int fd = buds.make(true);
            n << QVariant::fromValue(QDBusObjectPath(m.path())) << QVariant::fromValue(QDBusUnixFileDescriptor(fd)) << QVariantMap();
            ::close(fd);
            bus.asyncCall(n);
        }
        return true;
    }
    void change(const QString &path, const QString &iface, const QVariantMap &p)
    {
        QVariantMap &d = objects[QDBusObjectPath(path)][iface];
        for (auto it = p.begin(); it != p.end(); ++it) d.insert(it.key(), it.value());
        QDBusMessage s = QDBusMessage::createSignal(path, QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        s << iface << p << QStringList();
        bus.send(s);
    }
    void add(const QString &path, const Interfaces &i)
    {
        objects.insert(QDBusObjectPath(path), i);
        QDBusMessage s = QDBusMessage::createSignal(QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesAdded"));
        s << QVariant::fromValue(QDBusObjectPath(path)) << QVariant::fromValue(i);
        bus.send(s);
    }
    void remove(const QString &path)
    {
        const QStringList ifaces = objects.take(QDBusObjectPath(path)).keys();
        QDBusMessage s = QDBusMessage::createSignal(QStringLiteral("/"), QStringLiteral("org.freedesktop.DBus.ObjectManager"), QStringLiteral("InterfacesRemoved"));
        s << QVariant::fromValue(QDBusObjectPath(path)) << ifaces;
        bus.send(s);
    }
    int count(const QString &c) const { return int(calls.count(c)); }
};

// ---- A music app -----------------------------------------------------------------------

class FakePlayer : public QDBusVirtualObject
{
  public:
    QString status = QStringLiteral("Playing");
    QStringList calls;
    QDBusConnection bus;
    explicit FakePlayer(const QDBusConnection &b) : bus(b) {}
    QString introspect(const QString &) const override { return {}; }
    bool handleMessage(const QDBusMessage &m, const QDBusConnection &c) override
    {
        if (m.member() == QLatin1String("GetAll")) {
            const bool player = m.arguments().first().toString().endsWith(QLatin1String("Player"));
            c.send(m.createReply(player ? QVariantMap{{"PlaybackStatus", status}, {"CanPause", true}, {"Metadata", QVariantMap{{"xesam:title", "Night Ferry"}}}} : QVariantMap{{"Identity", "Zirah Audio"}}));
            return true;
        }
        calls << m.member();
        c.send(m.createReply());
        if (m.member() == QLatin1String("Pause")) set(QStringLiteral("Paused"));
        if (m.member() == QLatin1String("Play")) set(QStringLiteral("Playing"));
        return true;
    }
    void set(const QString &s)
    {
        status = s;
        QDBusMessage m = QDBusMessage::createSignal(QStringLiteral("/org/mpris/MediaPlayer2"), QStringLiteral("org.freedesktop.DBus.Properties"), QStringLiteral("PropertiesChanged"));
        m << QStringLiteral("org.mpris.MediaPlayer2.Player") << QVariantMap{{"PlaybackStatus", s}} << QStringList();
        bus.send(m);
    }
};

// ---- PipeWire's programs ------------------------------------------------------------------

static void program(const QString &path, const QByteArray &body)
{
    QFile f(path);
    if (!f.open(QIODevice::WriteOnly)) std::abort();
    f.write("#!/bin/sh\n" + body);
    f.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner | QFileDevice::ExeOwner);
}
static QString fileText(const QString &path) { QFile f(path); return f.open(QIODevice::ReadOnly) ? QString::fromUtf8(f.readAll()) : QString(); }
static void write(const QString &path, const QByteArray &b) { QFile f(path); if (f.open(QIODevice::WriteOnly)) f.write(b); }

static QJsonValue ask(const QString &method, const QJsonArray &args = {}, QString *error = nullptr)
{
    static QDBusConnection bus = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("asker"));
    QDBusMessage m = QDBusMessage::createMethodCall(QStringLiteral("org.zirah.Earbuds"), QStringLiteral("/org/zirah/Earbuds"), QStringLiteral("org.zirah.Earbuds1"), QStringLiteral("Call"));
    m << method << QString::fromUtf8(QJsonDocument(args).toJson(QJsonDocument::Compact));
    QDBusPendingCallWatcher w(bus.asyncCall(m, 5000));
    until([&] { return w.isFinished(); });
    const QDBusMessage r = w.reply();
    if (error) *error = r.type() == QDBusMessage::ErrorMessage ? r.errorMessage() : QString();
    const QByteArray t = r.arguments().isEmpty() || r.type() == QDBusMessage::ErrorMessage ? QByteArray() : r.arguments().first().toString().toUtf8();
    const QJsonDocument d = QJsonDocument::fromJson(t);
    return d.isArray() ? QJsonValue(d.array()) : d.isObject() ? QJsonValue(d.object()) : QJsonValue(QString::fromUtf8(t));
}
static QJsonObject pairOf(const QString &address)
{
    for (const QJsonValue &v : ask(QStringLiteral("Status")).toObject().value(QLatin1String("pairs")).toArray())
        if (v.toObject().value(QLatin1String("address")).toString() == address) return v.toObject();
    return {};
}
static QJsonObject cardOf(const QString &kind)
{
    for (const QJsonValue &v : ask(QStringLiteral("Cards")).toArray()) if (v.toObject().value(QLatin1String("kind")).toString() == kind) return v.toObject();
    return {};
}
static int level(const QJsonObject &o, const char *which) { return o.value(QLatin1String(which)).toObject().value(QLatin1String("level")).toInt(-2); }

static QByteArray sealedAdvert(const Bytes &irk, const Bytes &key, bool open, int count, int l, int r, int box, QString *address)
{
    const auto aes = [](const uint8_t *k, const uint8_t *in) {
        Bytes o(16);
        int n = 0;
        EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
        EVP_EncryptInit_ex(c, EVP_aes_128_ecb(), nullptr, k, nullptr);
        EVP_CIPHER_CTX_set_padding(c, 0);
        EVP_EncryptUpdate(c, o.data(), &n, in, 16);
        EVP_CIPHER_CTX_free(c);
        return o;
    };
    uint8_t block[16] = {}, k[16];
    std::reverse_copy(irk.begin(), irk.end(), k);
    block[13] = 0x70; block[14] = 0x81; block[15] = uint8_t(0x90 + count);
    const Bytes h = aes(k, block);
    *address = QStringLiteral("70:81:%1:%2:%3:%4").arg(0x90 + count, 2, 16, QLatin1Char('0')).arg(h[13], 2, 16, QLatin1Char('0')).arg(h[14], 2, 16, QLatin1Char('0')).arg(h[15], 2, 16, QLatin1Char('0')).toUpper();
    uint8_t plain[16] = {0, uint8_t(l), uint8_t(r), uint8_t(box)};
    Bytes d = hex("07190124207588940000 00");
    d[8] = uint8_t((open ? 0x30 : 0x38) | (count & 7));
    d.resize(11);
    for (uint8_t b : aes(key.data(), plain)) d.push_back(b);
    return QByteArray(reinterpret_cast<const char *>(d.data()), qsizetype(d.size()));
}

int main(int argc, char **argv)
{
    QTemporaryDir tmp;
    const QString dir = tmp.path();
    qputenv("DBUS_SYSTEM_BUS_ADDRESS", qgetenv("DBUS_SESSION_BUS_ADDRESS"));
    qputenv("HOME", (dir + "/home").toLocal8Bit());
    QDir().mkpath(dir + "/home");
    qputenv("T", dir.toLocal8Bit());
    qputenv("PATH", (dir + ":").toLocal8Bit() + qgetenv("PATH"));
    write(dir + "/sink", "40");
    write(dir + "/volume", "0.60");
    program(dir + "/wpctl", R"SH(case "$1" in
inspect) case $(cat $T/sink) in 40) n=bluez_output.AA_BB_CC_00_11_22.1;; *) n=alsa_output.speakers;; esac; echo "  * node.name = \"$n\"";;
set-default) echo "$2" > $T/sink; echo "default $2" >> $T/log;;
get-volume) echo "Volume: $(cat $T/volume)";;
set-volume) echo "$3" > $T/volume; echo "volume $3" >> $T/log;;
esac)SH");
    program(dir + "/pw-dump", R"SH(case $(cat $T/sink) in 40) n=bluez_output.AA_BB_CC_00_11_22.1;; *) n=alsa_output.speakers;; esac
cat <<X
[{"id":40,"type":"PipeWire:Interface:Node","info":{"props":{"media.class":"Audio/Sink","node.name":"bluez_output.AA_BB_CC_00_11_22.1","priority.session":1010}}},
{"id":31,"type":"PipeWire:Interface:Node","info":{"props":{"media.class":"Audio/Sink","node.name":"alsa_output.speakers","priority.session":1000}}},
{"id":30,"type":"PipeWire:Interface:Node","info":{"props":{"media.class":"Audio/Sink","node.name":"alsa_output.hdmi","priority.session":600}}},
{"id":5,"type":"PipeWire:Interface:Metadata","metadata":[{"key":"default.audio.sink","value":{"name":"$n"}}]}]
X
)SH");
    program(dir + "/pw-cli", "echo \"cli $*\" >> $T/log\n");
    // The pretend microphone helper ends when its input does, as the real one: also when the
    // service (this test) dies, so none is left behind waiting for a file that never comes
    program(dir + "/mic", "echo \"name $1\" >> $T/log\n"
                          "(while [ -d $T ] && [ ! -e $T/micopen ]; do sleep 0.05; done; echo open\n"
                          " while [ -d $T ] && [ ! -e $T/micclosed ]; do sleep 0.05; done; echo closed) 2>/dev/null &\n"
                          "cat > $T/micdata\nkill $! 2>/dev/null\n");
    qputenv("ZIRAH_EARBUDS_TEST_MIC", (dir + "/mic").toLocal8Bit());
    qputenv("ZIRAH_EARBUDS_TEST_AAC", "0");          // as without the "aac" add-on, at first
    qputenv("ZIRAH_EARBUDS_TEST_TALK_MS", "1500");   // the music comes back after this long without a word

    QCoreApplication app(argc, argv);
    qDBusRegisterMetaType<Interfaces>();
    qDBusRegisterMetaType<Managed>();
    qDBusRegisterMetaType<QMap<quint16, QDBusVariant>>();
    Channel::testLine = openPods;

    const QString adapter = QStringLiteral("/org/bluez/hci0"), me = QStringLiteral("11:22:33:44:55:66");
    const QString podsPath = adapter + "/dev_AA_BB_CC_00_11_22", podsAt = QStringLiteral("AA:BB:CC:00:11:22");
    const QString budsPath = adapter + "/dev_AA_BB_CC_00_11_33", budsAt = QStringLiteral("AA:BB:CC:00:11:33");
    const QString anyPath = adapter + "/dev_AA_BB_CC_00_11_44", anyAt = QStringLiteral("AA:BB:CC:00:11:44");
    const QString kDev = QStringLiteral("org.bluez.Device1");
    const QStringList music{QStringLiteral("0000110b-0000-1000-8000-00805f9b34fb"), QStringLiteral("0000111e-0000-1000-8000-00805f9b34fb")};

    QDBusConnection blue = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("bluez"));
    FakeBluez bluez(blue);
    bluez.objects.insert(QDBusObjectPath(adapter), {{"org.bluez.Adapter1", {{"Address", me}, {"Powered", true}, {"Modalias", "usb:v1D6Bp0246d0552"}}},
                                                    {"org.bluez.AdvertisementMonitorManager1", {{"SupportedMonitorTypes", QStringList{"or_patterns"}}, {"SupportedFeatures", QStringList{"controller-patterns"}}}}});
    bluez.objects.insert(QDBusObjectPath(podsPath), {{kDev, {{"Address", podsAt}, {"Alias", "Anna’s AirPods Pro"}, {"Paired", true}, {"Connected", true}, {"Trusted", true}, {"ServicesResolved", true},
                                                             {"Icon", "audio-headphones"}, {"Modalias", "bluetooth:v004Cp2024d7E19"}, {"UUIDs", music}}}});
    CHECK(blue.registerVirtualObject(QStringLiteral("/"), &bluez, QDBusConnection::SubPath));
    CHECK(blue.registerService(QStringLiteral("org.bluez")));
    QDBusConnection songs = QDBusConnection::connectToBus(QDBusConnection::SessionBus, QStringLiteral("player"));
    FakePlayer player(songs);
    CHECK(songs.registerVirtualObject(QStringLiteral("/org/mpris/MediaPlayer2"), &player));
    CHECK(songs.registerService(QStringLiteral("org.mpris.MediaPlayer2.test")));

    Service service;
    CHECK(service.start().isEmpty());
    int held = 0;
    QObject::connect(&service, &Service::Held, &app, [&] { ++held; });
    const QString log = dir + "/log";

    // ---- AirPods connect and say how they are
    CHECK(until([&] { return pods.has(hex("040004000f00ffffffffff")); }));
    pods.say(hex("040004000400 03 02014f0201 0401520201 08012e0201"));
    pods.say(hex("040004000600 0000"));
    CHECK(until([&] { return pairOf(podsAt).value("ready").toBool() && pairOf(podsAt).value("worn").toInt() == 2; }));
    QJsonObject p = pairOf(podsAt);
    CHECK(level(p, "left") == 82 && level(p, "right") == 79 && level(p, "box") == 46 && p.value("lowest").toInt() == 79);
    CHECK(p.value("brand").toString() == "apple" && p.value("can").toObject().value("adaptive").toBool() && p.value("can").toObject().value("ask").toBool());
    CHECK(p.value("set").toObject().value("noise").toInt() == 1 && p.value("set").toObject().value("conversation").toInt() == 1);
    CHECK(cardOf("line").value("pair").toObject().value("name").toString() == QString::fromUtf8("Anna’s AirPods Pro"));
    CHECK(until([&] { return bluez.count("hci0 RegisterPlayer") == 1; }));

    spin(150);
    CHECK(!fileText(log).contains("name "));                // no microphone helper without the "aac" add-on

    // ---- One bud comes out: pause, the card, and on again
    spin(150);
    pods.say(hex("040004000600 0100"));                      // the right one (first) is out
    CHECK(until([&] { return player.calls == QStringList{"Pause"}; }));
    CHECK(until([&] { return cardOf("out").value("title").toString() == "Night Ferry"; }) && cardOf("out").value("side").toString() == "right");
    pods.say(hex("040004000600 0000"));
    CHECK(until([&] { return player.calls == QStringList{"Pause", "Play"}; }) && until([&] { return cardOf("out").isEmpty(); }));
    // Paused by the person: a bud doesn't start it
    spin(100);
    player.calls.clear();
    player.set("Paused");
    spin(100);
    pods.say(hex("040004000600 0100")); spin(200); pods.say(hex("040004000600 0000")); spin(300);
    CHECK(player.calls.isEmpty());
    // Both out: paused, to the speakers, and back without starting
    player.set("Playing"); spin(150);
    write(log, {});
    pods.say(hex("040004000600 0101"));
    CHECK(until([&] { return player.calls == QStringList{"Pause"} && fileText(log).contains("default 31"); }));
    pods.say(hex("040004000600 0000"));
    CHECK(until([&] { return fileText(log).contains("default 40"); }));
    spin(200);
    CHECK(player.calls == QStringList{"Pause"});
    // Play anyway
    player.set("Playing"); spin(150);
    player.calls.clear();
    pods.say(hex("040004000600 0100"));
    CHECK(until([&] { return !cardOf("out").isEmpty(); }));
    CHECK(ask("Act", {cardOf("out").value("id"), "anyway"}).toString() == "true");
    CHECK(until([&] { return player.calls == QStringList{"Pause", "Play"}; }));
    pods.say(hex("040004000600 0000")); spin(250);
    CHECK(player.calls.size() == 2);
    // Sound comes from the speakers: a bud coming out means nothing
    write(dir + "/sink", "31");
    player.calls.clear();
    pods.say(hex("040004000600 0100")); spin(400);
    CHECK(player.calls.isEmpty());
    pods.say(hex("040004000600 0000")); spin(200);
    write(dir + "/sink", "40");

    // ---- Conversation Awareness: quieter, and back
    write(log, {});
    pods.say(hex("040004004b0002000101"));
    CHECK(until([&] { return fileText(log).contains("volume 0.21"); }));
    pods.say(hex("040004004b0002000108"));
    CHECK(until([&] { return fileText(log).contains("volume 0.60"); }));
    // "Stopped speaking" (3) brings it back too
    write(log, {});
    pods.say(hex("040004004b0002000102"));
    CHECK(until([&] { return fileText(log).contains("volume 0.21"); }));
    pods.say(hex("040004004b0002000103"));
    CHECK(until([&] { return fileText(log).contains("volume 0.60"); }));
    // No word after speaking (a longer report, as newer firmware may send): back by itself
    write(log, {});
    pods.say(hex("040004004b000200010100"));
    CHECK(until([&] { return fileText(log).contains("volume 0.21"); }));
    spin(600);
    CHECK(!fileText(log).contains("volume 0.60"));
    CHECK(until([&] { return fileText(log).contains("volume 0.60"); }, 3000));
    // "Back to normal" before the quieter was done: it stays as loud as it was
    write(log, {});
    pods.say(hex("040004004b0002000101"));
    pods.say(hex("040004004b0002000109"));
    spin(700);
    CHECK(!fileText(log).contains("volume ") && fileText(dir + "/volume").trimmed() == "0.60");
    // The person turns it up while it's quieter: theirs stays
    pods.say(hex("040004004b0002000101"));
    CHECK(until([&] { return fileText(log).contains("volume 0.21"); }));
    write(dir + "/volume", "0.45");
    pods.say(hex("040004004b0002000103"));
    spin(500);
    CHECK(fileText(dir + "/volume").trimmed() == "0.45");
    write(dir + "/volume", "0.60");

    // ---- Settings and presses
    QString error;
    ask("Set", {podsAt, "noise", 3}, &error);
    CHECK(error.isEmpty() && until([&] { return pods.has(hex("0400040009000d04000000")); }));
    CHECK(until([&] { return pairOf(podsAt).value("set").toObject().value("noise").toInt() == 3; }));
    // They don't take Adaptive: the page shows the mode they stayed in
    podsNoAdaptive = true;
    ask("Set", {podsAt, "noise", 1}, &error);
    CHECK(until([&] { return pairOf(podsAt).value("set").toObject().value("noise").toInt() == 1; }));
    ask("Set", {podsAt, "noise", 3}, &error);
    spin(200);
    CHECK(error.isEmpty() && until([&] { return pairOf(podsAt).value("set").toObject().value("noise").toInt() == 1; }));
    podsNoAdaptive = false;
    ask("Set", {podsAt, "noise", 9}, &error);
    CHECK(!error.isEmpty());
    ask("Set", {podsAt, "cycle", 6}, &error);
    ask("Set", {podsAt, "holdLeft", 1}, &error);
    CHECK(until([&] { return pods.has(hex("0400040009003908000000")); }));
    pods.say(hex("0400040019000801"));
    CHECK(until([&] { return held == 1; }));
    player.calls.clear();
    const auto press = [&](QDBusConnection &from, const QString &what) {
        from.asyncCall(QDBusMessage::createMethodCall(bluez.client, QStringLiteral("/org/zirah/earbuds/player"), QStringLiteral("org.mpris.MediaPlayer2.Player"), what));
    };
    press(blue, "Pause");
    CHECK(until([&] { return player.calls == QStringList{"Pause"}; }));
    press(blue, "Pause");                                   // the same button, while nothing plays
    CHECK(until([&] { return player.calls == QStringList{"Pause", "Play"}; }));
    press(songs, "Next"); spin(150);                        // someone who isn't BlueZ
    CHECK(player.calls.size() == 2);

    // ---- One warning at 10 %
    pods.say(hex("040004000400 02 02010a0201 04012e0201"));
    CHECK(until([&] { return !cardOf("low").isEmpty(); }) && cardOf("low").value("side").toString() == "right" && cardOf("low").value("other").toInt() == 46);
    ask("Act", {cardOf("low").value("id"), "ok"});
    pods.say(hex("040004000400 02 0201090201 04012d0201")); spin(150);
    CHECK(cardOf("low").isEmpty());

    // ---- Without the "aac" add-on, the AirPods' own microphone stays off: headset mode, and the page says why
    {
        const QJsonObject q = pairOf(podsAt);
        CHECK(q.value("needsAac").toBool() && q.value("headsetMode").toBool() && q.value("mic").toString() == "off" && !pods.has(kMicStart));
        CHECK(!ask("Status").toObject().value("aac").toBool());
    }
    qputenv("ZIRAH_EARBUDS_TEST_AAC", "1");
    ask("Set", {podsAt, "headsetMode", 0});
    CHECK(until([&] { return !pairOf(podsAt).value("needsAac").toBool() && !pairOf(podsAt).value("headsetMode").toBool(); }));
    CHECK(until([&] { return fileText(log).contains(QString::fromUtf8("name Anna’s AirPods Pro")); }));   // the helper, waiting for an app

    // ---- The stereo microphone: only while an app has it open
    CHECK(!pods.has(kMicStart));
    write(dir + "/micopen", "x");
    CHECK(until([&] { return pods.count(kMicStart) == 1 && pairOf(podsAt).value("mic").toString() == "starting"; }));
    pods.say(hex("0400040058000100 aaaaaaaaaaaaaaaaaaaaaaaaaaaa 0100000003 010203 b500000002 0405"));
    CHECK(until([&] { return pairOf(podsAt).value("mic").toString() == "running"; }));
    CHECK(until([&] { return fileText(dir + "/micdata").toLatin1() == QByteArray::fromHex("0300010203" "02000405"); }));
    write(dir + "/micclosed", "x");
    CHECK(until([&] { return pods.count(kMicStop) == 1 && pairOf(podsAt).value("mic").toString() == "waiting" && fileText(log).contains("cli send-command 40 Suspend"); }));
    // Headset mode takes it away, stereo brings it back; this time they don't answer
    ask("Set", {podsAt, "headsetMode", 1}); spin(100);
    CHECK(pairOf(podsAt).value("mic").toString() == "off");
    QFile::remove(dir + "/micclosed");
    pods.got.clear();
    ask("Set", {podsAt, "headsetMode", 0});
    CHECK(until([&] { return !cardOf("mic").isEmpty(); }, 9500) && pods.count(kMicStart) == 3 && pairOf(podsAt).value("headsetMode").toBool());

    // ---- The keys, and the case
    const Bytes irk = hex("000102030405060708090a0b0c0d0e0f"), key = hex("f0e0d0c0b0a090807060504030201000");
    Bytes keys = hex("040004003100 02 01001000");
    keys.insert(keys.end(), irk.begin(), irk.end());
    for (uint8_t b : hex("04001000")) keys.push_back(b);
    keys.insert(keys.end(), key.begin(), key.end());
    pods.say(keys);
    CHECK(until([&] { return fileText(dir + "/home/.config/zirah/earbuds.json").contains("000102030405060708090a0b0c0d0e0f"); }, 5000));
    CHECK((QFile(dir + "/home/.config/zirah/earbuds.json").permissions() & (QFileDevice::ReadGroup | QFileDevice::ReadOther)) == 0);
    bluez.change(podsPath, kDev, {{"Connected", false}});
    CHECK(until([&] { return !pairOf(podsAt).value("connected").toBool(); }) && until([&] { return bluez.count("hci0 RegisterMonitor") == 1; }));
    QString from;
    QByteArray ad = sealedAdvert(irk, key, true, 1, 88, 90, 44 | 0x80, &from);
    const QString adPath = adapter + "/dev_AD";
    const auto shout = [&](const QString &address, const QByteArray &data) {
        QMap<quint16, QDBusVariant> d{{0x004c, QDBusVariant(data)}};
        if (bluez.objects.contains(QDBusObjectPath(adPath))) bluez.remove(adPath);
        bluez.add(adPath, {{kDev, {{"Address", address}, {"Paired", false}, {"ManufacturerData", QVariant::fromValue(d)}}}});
    };
    shout("70:81:91:00:00:01", ad);                           // the same words from someone else's
    spin(250);
    CHECK(cardOf("case").isEmpty());
    shout(from, ad);
    CHECK(until([&] { return !cardOf("case").isEmpty(); }));
    p = cardOf("case").value("pair").toObject();
    CHECK(level(p, "left") == 88 && level(p, "right") == 90 && level(p, "box") == 44 && p.value("box").toObject().value("charging").toBool());
    bluez.calls.clear();
    ask("Act", {cardOf("case").value("id"), "connect", true});
    CHECK(until([&] { return bluez.calls.contains("dev_AA_BB_CC_00_11_22 Connect"); }) && pairOf(podsAt).value("bySelf").toBool() && cardOf("case").isEmpty());
    // Closed and opened again: they connect without a card
    ad = sealedAdvert(irk, key, false, 2, 88, 90, 44, &from); shout(from, ad); spin(100);
    ad = sealedAdvert(irk, key, true, 3, 88, 90, 44, &from); shout(from, ad);
    CHECK(until([&] { return bluez.calls.count("dev_AA_BB_CC_00_11_22 Connect") == 2; }) && cardOf("case").isEmpty());
    // They don't answer
    spin(100);
    bluez.connectFails = true;
    ask("Connect", {podsAt});
    CHECK(until([&] { return !cardOf("silent").isEmpty(); }));
    bluez.connectFails = false;

    // ---- With an iPhone: off, then on
    pods.got.clear();
    bluez.change(podsPath, kDev, {{"Connected", true}});
    CHECK(until([&] { return pods.has(hex("040004000f00ffffffffff")); }));
    CHECK(cardOf("silent").isEmpty());
    pods.say(hex("040004000400 02 0201500201 0401500201"));
    pods.say(hex("040004000600 0000"));
    pods.say(hex("040004002e00 020002 112233445566 0201 AABBCCDDEEFF 0215"));
    CHECK(until([&] { return pairOf(podsAt).value("ready").toBool(); }));
    CHECK(until([&] { return pods.has(hex("0400040009001a06000000")); }));      // what they don't keep is told again
    player.set("Paused"); spin(100);
    pods.say(hex("040004000e00 FFEEDDCCBBAA 02"));
    CHECK(until([&] { return pairOf(podsAt).contains("elsewhere"); }));
    player.calls.clear();
    player.set("Playing");
    CHECK(until([&] { return !cardOf("elsewhere").isEmpty(); }) && cardOf("elsewhere").value("host").isString() && !cardOf("elsewhere").value("call").toBool());
    // This computer never takes part in Apple's switching: it says nothing to them about it, ever
    CHECK(!pods.has(hex("0400040009000601000000")));
    for (const Bytes &b : pods.got) CHECK(!(b.size() > 6 && b[4] == 0x10));
    player.set("Paused"); spin(100);
    Bytes give = hex("040004001100 FFEEDDCCBBAA 2200 01e15f");
    for (char c : std::string("audioRoutingSetOwnershipToFalse")) give.push_back(uint8_t(c));
    pods.say(give); spin(200);
    CHECK(!pods.has(hex("0400040009000600000000")));
    write(dir + "/sink", "40");

    // ---- Galaxy Buds
    bluez.add(budsPath, {{kDev, {{"Address", budsAt}, {"Alias", "Maya’s Buds"}, {"Paired", true}, {"Connected", true}, {"Trusted", false}, {"ServicesResolved", true}, {"Icon", "audio-headset"},
                                 {"UUIDs", music + QStringList{"2e73a4ad-332d-41fc-90e2-16bef06523f2", "d908aab5-7a90-4cbe-8641-86a553db0154"}}}}});
    CHECK(until([&] { return buds.theirs >= 0; }));
    Bytes x(62, 0);
    x[0] = 12; x[2] = 64; x[3] = 61; x[6] = 0x11; x[7] = 70; x[10] = 0xff; x[11] = 0x22; x[12] = 1; x[21] = 6;
    spin(100);
    buds.say(GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::ExtendedStatus, x, true));
    CHECK(until([&] { return pairOf(budsAt).value("ready").toBool(); }));
    p = pairOf(budsAt);
    CHECK(p.value("model").toString() == "Galaxy Buds3 Pro" && level(p, "left") == 64 && level(p, "box") == 70 && p.value("set").toObject().value("noise").toInt() == 1);
    CHECK(!p.value("can").toObject().value("switching").toBool() && p.value("can").toObject().value("find").toBool() && p.value("mic").toString() == "off");
    ask("Set", {budsAt, "noise", 2}, &error);
    const Bytes open = GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::SetNoise, hex("02"));
    CHECK(error.isEmpty() && until([&] { Bytes all; for (const Bytes &b : buds.got) all.insert(all.end(), b.begin(), b.end()); return std::search(all.begin(), all.end(), open.begin(), open.end()) != all.end(); }));
    ask("Beep", {budsAt, true}, &error);
    CHECK(!error.isEmpty());                                  // in the ears: never
    CHECK(until([&] { return bluez.calls.contains("dev_AA_BB_CC_00_11_33 Set org.bluez.Device1 Trusted"); }));

    // ---- Headphones of no particular make
    bluez.add(anyPath, {{kDev, {{"Address", anyAt}, {"Alias", "TWS-i12"}, {"Paired", true}, {"Connected", true}, {"Trusted", true}, {"ServicesResolved", true}, {"Icon", "audio-headset"}, {"UUIDs", music}}},
                        {"org.bluez.Battery1", {{"Percentage", QVariant::fromValue(uchar(70))}}}});
    CHECK(until([&] { return pairOf(anyAt).value("ready").toBool(); }));
    p = pairOf(anyAt);
    CHECK(p.value("brand").toString() == "other" && level(p, "one") == 70 && !p.value("can").toObject().value("noise").toBool() && p.value("shape").toString() == "round" && p.value("can").toObject().value("headsetMic").toBool());
    bluez.change(anyPath, "org.bluez.Battery1", {{"Percentage", QVariant::fromValue(uchar(9))}});
    CHECK(until([&] { return cardOf("low").value("pair").toObject().value("address").toString() == anyAt; }) && cardOf("low").value("side").toString() == "both");
    // Charged again: the warning goes, and comes back when it's low once more
    for (const int level : {60, 8}) {
        bluez.change(anyPath, "org.bluez.Battery1", {{"Percentage", QVariant::fromValue(uchar(level))}});
        CHECK(until([&] { return cardOf("low").isEmpty() == (level == 60); }));
    }
    ask("Set", {anyAt, "noise", 1}, &error);
    CHECK(!error.isEmpty());
    // A speaker isn't one of these
    bluez.add(adapter + "/dev_S", {{kDev, {{"Address", "AA:BB:CC:00:11:55"}, {"Alias", "JBL Flip 6"}, {"Paired", true}, {"Connected", true}, {"ServicesResolved", true}, {"Icon", "audio-card"}, {"UUIDs", music}}}});
    spin(200);
    CHECK(pairOf("AA:BB:CC:00:11:55").isEmpty());

    // ---- Forgotten elsewhere: forgotten here
    bluez.remove(anyPath);
    CHECK(until([&] { return pairOf(anyAt).isEmpty(); }) && cardOf("low").isEmpty());
    CHECK(!fileText(dir + "/home/.config/zirah/earbuds.json").contains(anyAt));
    // ---- Who may ask
    qputenv("ZIRAH_EARBUDS_TEST_CALLER", "own");
    ask("Status", {}, &error); CHECK(error.isEmpty());
    ask("Cards", {}, &error); CHECK(!error.isEmpty());
    qputenv("ZIRAH_EARBUDS_TEST_CALLER", "");
    ask("Status", {}, &error); CHECK(!error.isEmpty());
    ask("Set", {podsAt, "noise", 1}, &error); CHECK(!error.isEmpty());

    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
