// The earbuds' bytes and rules, without Bluetooth: real packets from the two
// projects that wrote the formats down, made-up ones, and cut-off ones.
#include "advert.h"
#include "apple.h"
#include "galaxy.h"
#include "plain.h"
#include "rules.h"

#include <openssl/evp.h>

#include <algorithm>
#include <cstdio>
#include <random>

using namespace earbuds;

static int failed = 0, passed = 0;
#define CHECK(x) do { if (x) ++passed; else { ++failed; std::printf("FAIL %s:%d  %s\n", __func__, __LINE__, #x); } } while (0)

static Bytes hex(const char *s)
{
    Bytes b;
    int hi = -1;
    for (; *s; ++s) {
        const int v = *s >= '0' && *s <= '9' ? *s - '0' : *s >= 'a' && *s <= 'f' ? *s - 'a' + 10 : *s >= 'A' && *s <= 'F' ? *s - 'A' + 10 : -1;
        if (v < 0) continue;
        if (hi < 0) hi = v; else { b.push_back(uint8_t(hi * 16 + v)); hi = -1; }
    }
    return b;
}

template<class T> struct Seen {
    T talk;
    std::vector<Bytes> sent;
    std::vector<Event> events;
    std::vector<Bytes> sound;
    std::vector<int> wakes;          // what it asked to be woken for
    explicit Seen(const Model &m) : talk(m)
    {
        talk.send = [this](Bytes b) { sent.push_back(std::move(b)); };
        talk.wake = [this](int, int what) { wakes.push_back(what); };
        talk.event = [this](const Event &e) { events.push_back(e); };
        talk.audio = [this](View v) { sound.emplace_back(v.begin(), v.end()); };
    }
    int count(Event::Kind k) const { return int(std::count_if(events.begin(), events.end(), [k](const Event &e) { return e.kind == k; })); }
    Bytes last() const { return sent.empty() ? Bytes{} : sent.back(); }
};

static Bytes info(std::initializer_list<const char *> words)
{
    Bytes b = hex("04 00 04 00 1d 00 02 d5 00 04 00");
    for (const char *w : words) { for (; *w; ++w) b.push_back(uint8_t(*w)); b.push_back(0); }
    return b;
}

static void models()
{
    const auto p = recognise("bluetooth:v004Cp2024d7E19", {}, "Anna's AirPods Pro");
    CHECK(p && p->name == "AirPods Pro 2 (USB-C)" && p->can.adaptive && p->can.stereoMic == 2 && p->can.ask);
    const auto one = recognise("bluetooth:v004Cp2002d0000", {}, "x");
    CHECK(one && !one->can.noise && one->can.ears && one->can.caseBattery && !one->can.hold);
    // AirPods 4 with noise cancellation: everything but a swipe for the volume (their stems are pressed)
    const auto four = recognise("bluetooth:v004Cp201Bd0000", {}, "x");
    CHECK(four && four->can.adaptive && four->can.conversation && four->can.level && four->can.personal && !four->can.swipe && four->can.hold);
    CHECK(p->can.swipe && airpodsByNumber("A3056") && !airpodsByNumber("A3056")->can.swipe);
    const auto max = recognise("bluetooth:v004Cp200Ad0000", {}, "x");
    CHECK(max && max->can.headset && max->can.noise && !max->can.adaptive && !max->can.caseBattery);
    CHECK(!recognise("bluetooth:v004Cp2006d0000", {}, "Beats Solo"));
    CHECK(!recognise("bluetooth:v004C", {}, "AirPods"));
    CHECK(!recognise("", {}, "AirPods Pro"));                       // a name alone proves nothing
    const auto g = recognise("", {"0000110b-0000-1000-8000-00805f9b34fb", "d908aab5-7a90-4cbe-8641-86a553db0154"}, "My buds");
    CHECK(g && g->name == "Galaxy Buds3 Pro" && g->samsung == GBuds3Pro && g->can.conversation);
    CHECK(recognise("", {}, "Galaxy Buds2 Pro (1234)")->samsung == GBuds2Pro);
    CHECK(recognise("", {}, "Galaxy Buds2 (1234)")->samsung == GBuds2);
    CHECK(recognise("", {}, "Galaxy Buds+ (1234)")->samsung == GBudsPlus);
    CHECK(recognise("", {}, "Galaxy Buds (1234)")->samsung == GBuds);
    CHECK(recognise("", {}, "Galaxy Buds4 Pro")->samsung == GBuds4Pro);
    CHECK(!recognise("", {}, "Maya's Buds2"));
    CHECK(!recognise("", {}, "Galaxy S25"));
    CHECK(!galaxyCan(GBudsLive, 5).open && galaxyCan(GBudsLive, 5).cancel && galaxyCan(GBudsLive, 5).noise);
    CHECK(!galaxyCan(GBudsPlus, 12).cancel && galaxyCan(GBudsPlus, 12).open);
    CHECK(galaxyCan(GBuds4, 1).adaptive && !galaxyCan(GBuds3, 1).adaptive);
}

static void anyMake()
{
    const std::vector<std::string> both{"0000110B-0000-1000-8000-00805F9B34FB", "0000111e-0000-1000-8000-00805f9b34fb"}, music{"0000110b-0000-1000-8000-00805f9b34fb"};
    const auto sony = anyOther("audio-headset", both, "WH-1000XM5");
    CHECK(sony && sony->brand == Brand::Other && sony->shape == "headset" && sony->family == "headphones" && sony->can.headsetMic && !sony->can.noise && !sony->can.ears);
    const auto cheap = anyOther("audio-headset", both, "TWS-i12");
    CHECK(cheap && cheap->shape == "round" && cheap->family == "earbuds");
    CHECK(anyOther("audio-card", both, "Soundcore Earbuds") && !anyOther("audio-card", both, "A2DP-113") && !anyOther("audio-card", both, "JBL Flip 6"));
    CHECK(!anyOther("audio-headset", both, "Anker Soundcore Speaker") && !anyOther("phone", both, "Maya's buds") && !anyOther("", {}, "Earbuds"));
    CHECK(!anyOther("audio-headphones", music, "Headphones")->can.headsetMic && anyOther("audio-headphones", {}, "x"));
    CHECK(!anyOther("audio-headset", {"00001812-0000-1000-8000-00805f9b34fb"}, "x"));
    Seen<PlainTalk> p(*cheap);
    p.talk.start();
    CHECK(p.talk.state().ready && p.count(Event::Ready) == 1 && p.talk.state().lowest() == -1);
    p.talk.battery(70);
    CHECK(p.talk.state().lowest() == 70 && !p.talk.set("noise", 1) && p.sent.empty());
    p.talk.battery(255);
    CHECK(p.talk.state().lowest() == -1);
}

static void appleHello()
{
    Seen<AppleTalk> s(*airpods(0x2024));
    s.talk.start();
    CHECK(s.last() == hex("00 00 04 00 01 00 02 00 00 00 00 00 00 00 00 00"));
    s.talk.feed(hex("01 00 04 00 00 00 01 00 02 00 00 00 00 00 00 00"));
    CHECK(s.last() == hex("04 00 04 00 4d 00 d7 00 00 00 00 00 00 00"));
    s.talk.feed(hex("04 00 04 00 2b 00 d7 00"));
    CHECK(s.last() == hex("04 00 04 00 0f 00 ff ff ff ff ff"));
    CHECK(s.sent.size() == 3 && !s.talk.state().ready);
    // right (first) 64 %, left 64 % charging, the case 44 %
    s.talk.feed(hex("04 00 04 00 04 00 03 02 01 40 02 01 04 01 40 01 01 08 01 2c 02 01"));
    const State &t = s.talk.state();
    CHECK(t.ready && s.count(Event::Ready) == 1);
    CHECK(t.right.level == 64 && !t.right.charging && t.left.level == 64 && t.left.charging && t.box.level == 44);
    // the first is the right one: it's in the ear, the left one in the case
    s.talk.feed(hex("04 00 04 00 06 00 00 02"));
    CHECK(t.atRight == Place::Ear && t.atLeft == Place::Case && t.worn() == 1 && t.lowest() == 64);
    // the case went away: its last reading stays
    s.talk.feed(hex("04 00 04 00 04 00 03 04 01 30 02 01 02 01 2f 02 01 08 01 00 04 01"));
    CHECK(t.box.level == 44 && t.left.level == 48 && t.right.level == 47);
    // now the left one is first, so the ears swap
    CHECK(t.atLeft == Place::Ear && t.atRight == Place::Case);
    CHECK(s.count(Event::Ready) == 1);
    // A late wake-up changes nothing once they answered
    const size_t n = s.sent.size();
    s.talk.woken(1);
    CHECK(s.sent.size() == n);

    // AirPods that don't answer the features (0x2b): asked for their reports anyway
    Seen<AppleTalk> quiet(*airpods(0x201B));
    quiet.talk.start();
    quiet.talk.feed(hex("01 00 04 00 00 00 01 00 02 00 00 00 00 00 00 00"));
    CHECK(quiet.last() == hex("04 00 04 00 4d 00 d7 00 00 00 00 00 00 00") && quiet.wakes.size() == 1);
    quiet.talk.woken(quiet.wakes.back());
    CHECK(quiet.last() == hex("04 00 04 00 0f 00 ff ff ff ff ff") && quiet.sent.size() == 3);
    quiet.talk.woken(quiet.wakes.back());
    CHECK(quiet.sent.size() == 3);
    quiet.talk.feed(hex("04 00 04 00 04 00 02 02 01 40 02 01 04 01 40 01 01"));
    CHECK(quiet.talk.state().ready);
}

static void appleNoiseAnswer()
{
    Seen<AppleTalk> s(*airpods(0x201B));
    const Set &t = s.talk.state().set;
    s.talk.feed(hex("04 00 04 00 09 00 0d 02 00 00 00"));
    CHECK(t.noise == Noise::Cancel);
    // Asked, and no answer: it was the mode before
    CHECK(s.talk.set("noise", int(Noise::Adaptive)) && t.noise == Noise::Adaptive && s.wakes.size() == 1);
    s.talk.woken(s.wakes.back());
    CHECK(t.noise == Noise::Cancel);
    // They answer with it: it stays
    CHECK(s.talk.set("noise", int(Noise::Adaptive)));
    s.talk.feed(hex("04 00 04 00 09 00 0d 04 00 00 00"));
    s.talk.woken(s.wakes.back());
    CHECK(t.noise == Noise::Adaptive);
    // They answer with another one (a mode they don't take): theirs is shown at once
    CHECK(s.talk.set("noise", int(Noise::Open)) && t.noise == Noise::Open);
    s.talk.feed(hex("04 00 04 00 09 00 0d 04 00 00 00"));
    CHECK(t.noise == Noise::Adaptive);
    s.talk.woken(s.wakes.back());
    CHECK(t.noise == Noise::Adaptive);
    // Two quick asks: the later one's wait counts
    CHECK(s.talk.set("noise", int(Noise::Open)) && s.talk.set("noise", int(Noise::Cancel)));
    s.talk.woken(2);
    CHECK(t.noise == Noise::Cancel);
    s.talk.woken(2);
    CHECK(t.noise == Noise::Adaptive);
    // A mode number nobody knows changes nothing
    s.talk.feed(hex("04 00 04 00 09 00 0d 07 00 00 00"));
    CHECK(t.noise == Noise::Adaptive);
    s.talk.woken(2);                                         // (no ask waiting)
    CHECK(t.noise == Noise::Adaptive);
}

static void appleTalking()
{
    Seen<AppleTalk> s(*airpods(0x201B));
    const auto talk = [&](const char *level) { s.talk.feed(hex((std::string("04 00 04 00 4b 00 02 00 01 ") + level).c_str())); };
    // Each report of speaking counts; 8, 9 bring it back
    talk("01"); talk("02");
    CHECK(s.count(Event::TalkStarted) == 2 && s.events.back().value == 2);
    talk("08"); talk("09");
    CHECK(s.count(Event::TalkEnded) == 1 && s.events.back().value == 8);
    // 3, stopped speaking: back as well; 4 to 7 too, if 3 never came
    talk("01"); talk("03");
    CHECK(s.count(Event::TalkEnded) == 2 && s.events.back().value == 3);
    talk("08");
    CHECK(s.count(Event::TalkEnded) == 2);
    talk("02"); talk("06");
    CHECK(s.count(Event::TalkEnded) == 3);
    // Not speaking, then a "stopped": nothing; levels nobody knows: nothing
    talk("03"); talk("7f"); talk("00");
    CHECK(s.count(Event::TalkEnded) == 3 && s.count(Event::TalkStarted) == 4);
    // A longer report (newer firmware) still counts; a shorter one doesn't
    s.talk.feed(hex("04 00 04 00 4b 00 02 00 01 01 00 00"));
    CHECK(s.count(Event::TalkStarted) == 5);
    s.talk.feed(hex("04 00 04 00 4b 00 02 00 01"));
    s.talk.feed(hex("04 00 04 00 4b 00 03 00 01 01"));
    CHECK(s.count(Event::TalkStarted) == 5 && s.count(Event::TalkEnded) == 3);
}

static void appleShown()
{
    // The log shows settings and reports, never what names anyone or a key
    CHECK(AppleTalk::shown(hex("04 00 04 00 09 00 0d 04 00 00 00")) == "04 00 04 00 09 00 0d 04 00 00 00");
    CHECK(AppleTalk::shown(hex("04 00 04 00 4b 00 02 00 01 02")) == "04 00 04 00 4b 00 02 00 01 02");
    CHECK(AppleTalk::shown(hex("00 00 04 00 01 00 02 00 00 00 00 00 00 00 00 00")) == "00 00 04 00 01 00 02 00 00 00 00 00 00 00 00 00");
    Bytes keys = hex("04 00 04 00 31 00 02 01 00 10 00");
    for (int i = 0; i < 16; ++i) keys.push_back(uint8_t(0xa0 + i));
    CHECK(AppleTalk::shown(keys) == "04 00 04 00 31 00 (27 bytes, left out)");
    const std::string named = AppleTalk::shown(info({"Anna's AirPods", "A3056", "Apple Inc.", "SERIALCASE"}));
    CHECK(named.find("left out") != std::string::npos && named.find("41") == std::string::npos);
    CHECK(AppleTalk::shown(hex("04 00 04 00 2b 00 d7 00 aa bb cc dd ee ff")) == "04 00 04 00 2b 00 d7 00 (14 bytes)");
    CHECK(AppleTalk::shown(hex("04 00")) == "04 00");
    Bytes battery = hex("04 00 04 00 04 00 08");
    battery.resize(60, 0x01);
    CHECK(AppleTalk::shown(battery).size() == 32 * 3 - 1 + 4);
}

static void appleSettings()
{
    Seen<AppleTalk> s(*airpods(0x2024));
    const Set &t = s.talk.state().set;
    s.talk.feed(hex("04 00 04 00 09 00 0d 02 00 00 00"));
    CHECK(t.noise == Noise::Cancel);
    s.talk.feed(hex("04 00 04 00 09 00 2e 32 00 00 00"));
    s.talk.feed(hex("04 00 04 00 09 00 28 01 00 00 00"));
    s.talk.feed(hex("04 00 04 00 09 00 26 02 00 00 00"));
    s.talk.feed(hex("04 00 04 00 09 00 16 05 01 00 00"));
    CHECK(t.level == 50 && t.conversation == 1 && t.personal == 0 && t.holdRight == Hold::Ask && t.holdLeft == Hold::Noise);
    CHECK(s.talk.set("noise", int(Noise::Adaptive)) && s.last() == hex("04 00 04 00 09 00 0d 04 00 00 00"));
    CHECK(s.talk.set("conversation", 0) && s.last() == hex("04 00 04 00 09 00 28 02 00 00 00"));
    CHECK(s.talk.set("level", 100) && s.last() == hex("04 00 04 00 09 00 2e 64 00 00 00"));
    CHECK(!s.talk.set("level", 101) && !s.talk.set("noise", 7) && !s.talk.set("nonsense", 1) && !s.talk.set("ambient", 1));
    // a hold goes between two at least
    CHECK(!s.talk.set("cycle", kCycleCancel) && s.talk.set("cycle", kCycleCancel | kCycleOpen) && s.last() == hex("04 00 04 00 09 00 1a 06 00 00 00"));
    // Off needs allowing first
    s.talk.feed(hex("04 00 04 00 09 00 34 02 00 00 00"));
    const size_t n = s.sent.size();
    CHECK(s.talk.set("noise", 0) && s.sent.size() == n + 2 && s.sent[n] == hex("04 00 04 00 09 00 34 01 00 00 00") && s.last() == hex("04 00 04 00 09 00 0d 01 00 00 00"));
    // Ask Zirah only once they've said they can hand presses over
    CHECK(!s.talk.state().can.ask && !s.talk.set("holdLeft", int(Hold::Ask)));
    s.talk.feed(hex("04 00 04 00 09 00 39 00 00 00 00"));
    CHECK(s.talk.state().can.ask);
    // left = Ask Zirah, right = noise: raw holds come to us
    CHECK(s.talk.set("holdRight", int(Hold::Noise)) && s.last() == hex("04 00 04 00 09 00 39 00 00 00 00"));
    CHECK(s.talk.set("holdLeft", int(Hold::Ask)) && s.sent[s.sent.size() - 2] == hex("04 00 04 00 09 00 16 01 05 00 00") && s.last() == hex("04 00 04 00 09 00 39 08 00 00 00"));
    s.talk.feed(hex("04 00 04 00 19 00 08 01"));
    CHECK(s.count(Event::HeldForAsk) == 1 && s.events.back().side == Side::Left);
    s.talk.set("noise", int(Noise::Cancel));
    s.talk.feed(hex("04 00 04 00 19 00 08 02"));                     // the right one: the next mode
    CHECK(s.count(Event::HeldForAsk) == 1 && t.noise == Noise::Open);
    s.talk.feed(hex("04 00 04 00 19 00 08 02"));
    CHECK(t.noise == Noise::Cancel);
    CHECK(!s.talk.set("holdLeft", int(Hold::Volume)));
    // the first Pro has no Adaptive and no Ask Zirah
    Seen<AppleTalk> old(*airpods(0x200E));
    CHECK(!old.talk.set("noise", int(Noise::Adaptive)) && old.talk.set("noise", int(Noise::Open)) && !old.talk.set("holdLeft", int(Hold::Ask)));
    Seen<AppleTalk> plain(*airpods(0x2013));
    CHECK(!plain.talk.set("noise", 1) && plain.sent.empty());
}

static void appleInfo()
{
    Seen<AppleTalk> s(*airpods(0x2024));
    s.talk.feed(info({"Anna\x01's AirPods", "A3048", "Apple Inc.", "SERIALCASE", "81.2675000075000000.6814", "81.2675", "1.0.0", "com.apple.accessory.updater", "LEFTSERIAL", "RIGHTSERIAL"}));
    const State &t = s.talk.state();
    CHECK(t.name == "Anna's AirPods" && t.number == "A3048" && t.serials[0] == "SERIALCASE" && t.serials[1] == "LEFTSERIAL" && t.serials[2] == "RIGHTSERIAL");
    CHECK(t.firmware == "81.2675000075000000.6814" && s.last() == hex("04 00 04 00 30 00 05 00"));
    Bytes keys = hex("04 00 04 00 31 00 02 01 00 10 00");
    for (int i = 0; i < 16; ++i) keys.push_back(uint8_t(i));
    for (uint8_t b : hex("04 00 10 00")) keys.push_back(b);
    for (int i = 0; i < 16; ++i) keys.push_back(uint8_t(0x80 + i));
    s.talk.feed(keys);
    CHECK(s.count(Event::Keys) == 1 && s.talk.identityKey().size() == 16 && s.talk.advertKey().size() == 16 && s.talk.advertKey()[0] == 0x80);
    CHECK(s.talk.rename("Maya") && s.last() == hex("04 00 04 00 1a 00 01 04 00 4d 61 79 61"));
    CHECK(!s.talk.rename("") && !s.talk.rename("a\nb") && !s.talk.rename(std::string(300, 'a')));
}

static void appleMic()
{
    Seen<AppleTalk> s(*airpods(0x2024));
    s.talk.mic(true);
    CHECK(s.last() == hex("04 00 04 00 58 00 00 00 09 00 00 01 82 00 00 00 04 96 00"));
    s.talk.mic(false);
    CHECK(s.last() == hex("04 00 04 00 58 00 00 00 02 00 03 01"));
    Bytes p = hex("04 00 04 00 58 00 01 00");
    p.insert(p.end(), 14, 0xaa);
    for (int u = 0; u < 4; ++u) {
        for (uint8_t b : {0x01, 0x00, 0x00, 0x00, 0x05}) p.push_back(b);
        for (int i = 0; i < 5; ++i) p.push_back(uint8_t(u * 16 + i));
    }
    s.talk.feed(p);
    CHECK(s.sound.size() == 4 && s.sound[3] == hex("30 31 32 33 34"));
    p.resize(p.size() - 2);                 // the last one is cut off: the whole ones still count
    s.sound.clear();
    s.talk.feed(p);
    CHECK(s.sound.size() == 3);
    s.talk.feed(hex("04 00 04 00 55 00 01 01 00 32"));
    s.talk.feed(hex("04 00 04 00 55 00 01 01 00 19"));
    CHECK(s.count(Event::MicRunning) == 1 && s.count(Event::MicStopped) == 1);
}

// What they say about other devices (read only: this computer never joins Apple's own switching)
static void appleOthers()
{
    Seen<AppleTalk> s(*airpods(0x2024));
    s.talk.feed(hex("04 00 04 00 2e 00 02 01 02 11 22 33 44 55 66 02 01 AA BB CC DD EE FF 00 15"));
    CHECK(s.talk.others().size() == 2 && s.talk.others()[0].up && !s.talk.others()[1].up && s.talk.others()[1].address == "AA:BB:CC:DD:EE:FF");
    s.talk.feed(hex("04 00 04 00 0e 00 FF EE DD CC BB AA 02"));
    CHECK(s.events.back().kind == Event::Source && s.events.back().text == "AA:BB:CC:DD:EE:FF" && s.events.back().value == 2);
    Bytes ask = hex("04 00 04 00 11 00 FF EE DD CC BB AA 22 00 01 e1 5f");
    for (char c : std::string("audioRoutingSetOwnershipToFalse")) ask.push_back(uint8_t(c));
    s.talk.feed(ask);
    CHECK(s.events.back().kind == Event::GiveUp && s.events.back().text == "AA:BB:CC:DD:EE:FF");
}

static void galaxyFrames()
{
    const Bytes abc{'1', '2', '3', '4', '5', '6', '7', '8', '9'};
    CHECK(galaxyCheck(abc) == 0x31c3);               // CRC-16/XMODEM's published check value
    const Bytes on{1};
    const Bytes f = GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::SetNoise, on);
    CHECK(f.size() == 8 && f[0] == 0xfd && f[1] == 4 && f[2] == 0 && f[3] == 0x78 && f[4] == 1 && f[7] == 0xdd);
    const Bytes o = GalaxyTalk::frame(GBuds, GalaxyTalk::SetAmbient, on);
    CHECK(o[0] == 0xfe && o[1] == 0 && o[2] == 4 && o.back() == 0xee);
}

static Bytes extended(int model, int rev, int noise)
{
    Bytes b(62, 0);
    b[0] = uint8_t(rev); b[2] = 82; b[3] = 79; b[4] = 1; b[6] = 0x11; b[7] = 46; b[9] = 2; b[10] = 0xff; b[11] = 0x25; b[12] = uint8_t(noise);
    b[21] = model >= GBuds4 ? 0x0b : 0x06; b[23] = 1; b[24] = 1; b[26] = 1; b[28] = 1; b[42] = 0; b[43] = 0x01; b[50] = 1;
    return b;
}

static void galaxyTalk()
{
    Seen<GalaxyTalk> s(*galaxy(GBuds3Pro));
    s.talk.start();
    CHECK(s.sent.empty());
    const Bytes x = GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::ExtendedStatus, extended(GBuds3Pro, 12, 1), true);
    // noise on the line first, then the message in three pieces
    const Bytes junk = hex("00 fd ff 11 fd");
    s.talk.feed(junk);
    s.talk.feed(View(x).first(1)); s.talk.feed(View(x).subspan(1, 20)); s.talk.feed(View(x).subspan(21));
    const State &t = s.talk.state();
    CHECK(!t.ready);                                 // a false start that says it's 1 KB long holds it back …
    const Bytes more = GalaxyTalk::frame(GBuds3Pro, 0x10, Bytes(1000, 0));
    s.talk.feed(more);                               // … only until that many bytes came
    CHECK(t.ready && s.count(Event::Ready) == 1);
    CHECK(t.left.level == 82 && t.right.level == 79 && t.box.level == 46 && t.atLeft == Place::Ear && t.worn() == 2);
    CHECK(t.set.noise == Noise::Cancel && t.set.equalizer == 2 && t.set.holdLeft == Hold::Noise && t.set.holdRight == Hold::Ask);
    CHECK(t.set.cycle == (kCycleCancel | kCycleOpen) && t.set.conversation == 1 && t.set.oneBud == 1 && t.set.touch == 1);
    CHECK(s.sent.size() == 2 && s.sent[0][3] == GalaxyTalk::ManagerInfo && s.sent[1][3] == GalaxyTalk::GetAll);
    // one out, the other charging in the case
    s.talk.feed(GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::Status, hex("0c 50 4e 01 01 23 2d 04"), true));
    CHECK(t.atLeft == Place::Out && t.atRight == Place::Case && t.right.charging && !t.left.charging && t.left.level == 80);
    s.talk.feed(GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::NoiseUpdate, hex("02"), true));
    CHECK(t.set.noise == Noise::Open);
    CHECK(s.talk.set("noise", 1) && s.last()[3] == GalaxyTalk::SetNoise && s.last()[4] == 1);
    CHECK(!s.talk.set("noise", 3));                  // Adaptive came with Buds4
    CHECK(s.talk.set("holdRight", int(Hold::Volume)) && s.last()[3] == GalaxyTalk::TouchOption && s.last()[4] == 2 && s.last()[5] == 3);
    CHECK(s.talk.set("holdLeft", int(Hold::Ask)) && s.last()[4] == 5 && s.last()[5] == 3);
    s.talk.feed(GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::HeldOther, hex("01"), true));
    CHECK(s.count(Event::HeldForAsk) == 1 && s.events.back().side == Side::Left);
    CHECK(!s.talk.set("cycle", kCycleOff | kCycleCancel | kCycleOpen) && s.talk.set("cycle", kCycleOff | kCycleCancel));
    CHECK(s.talk.beep(true) && s.last()[3] == GalaxyTalk::FindStart);
    s.talk.feed(GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::Status, hex("0c 50 4e 01 01 13 2d 00"), true));
    CHECK(!s.talk.beep(true) && s.talk.beep(false));                // never into an ear
    // a wrong checksum is nothing
    Bytes bad = GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::NoiseUpdate, hex("00"), true);
    bad[5] ^= 1;
    s.talk.feed(bad);
    CHECK(t.set.noise == Noise::Cancel);
    Bytes all(60, 0);
    const char *v = "R630XXU0AYA1";
    for (int i = 0; v[i]; ++i) all[size_t(2 + i)] = uint8_t(v[i]);
    s.talk.feed(GalaxyTalk::frame(GBuds3Pro, GalaxyTalk::GetAll, all, true));
    CHECK(t.firmware == "R630XXU0AYA1" && t.number == "SM-R630");
}

static void galaxyOthers()
{
    Seen<GalaxyTalk> four(*galaxy(GBuds4Pro));
    four.talk.feed(GalaxyTalk::frame(GBuds4Pro, GalaxyTalk::ExtendedStatus, extended(GBuds4Pro, 2, 3), true));
    CHECK(four.talk.state().set.noise == Noise::Adaptive && four.talk.state().set.personal == 1);
    CHECK(four.talk.state().set.cycle == (kCycleOpen | kCycleAdaptive | kCycleCancel));
    CHECK(four.talk.set("cycle", kCycleCancel | kCycleOpen | kCycleAdaptive) && four.last()[4] == 0x0b && four.last()[5] == 0x0b);
    Seen<GalaxyTalk> live(*galaxy(GBudsLive));
    live.talk.feed(GalaxyTalk::frame(GBudsLive, GalaxyTalk::ExtendedStatus, extended(GBudsLive, 5, 1), true));
    CHECK(live.talk.state().set.noise == Noise::Cancel && !live.talk.set("noise", 2) && live.talk.set("noise", 0) && live.last()[3] == GalaxyTalk::SetReduction);
    Seen<GalaxyTalk> first(*galaxy(GBuds));
    first.talk.feed(GalaxyTalk::frame(GBuds, GalaxyTalk::ExtendedStatus, hex("05 00 50 4e 01 01 11 01 00 03 01 06 00 33 00"), true));
    const State &t = first.talk.state();
    CHECK(t.ready && t.worn() == 2 && t.set.noise == Noise::Open && t.set.ambient == 3 && t.set.equalizer == 2 && t.set.holdLeft == Hold::Noise && t.set.touch == 1);
    CHECK(first.talk.set("noise", 0) && first.last()[0] == 0xfe && first.last()[3] == GalaxyTalk::SetAmbient && first.last()[4] == 0);
    CHECK(first.talk.set("equalizer", 3) && first.last()[4] == 1 && first.last()[5] == 7);
    CHECK(!first.talk.set("noise", 1) && first.talk.set("ambient", 4) && !first.talk.set("ambient", 5));
    Seen<GalaxyTalk> plus(*galaxy(GBudsPlus));
    plus.talk.feed(GalaxyTalk::frame(GBudsPlus, GalaxyTalk::ExtendedStatus, hex("0c 00 50 4e 01 01 12 2e 01 02 00 03 00 22 00 00 00 00 00 00 00 00"), true));
    CHECK(plus.talk.state().atRight == Place::Out && plus.talk.state().set.noise == Noise::Open && plus.talk.state().box.level == 46 && plus.talk.state().set.seamless == 1);
}

static Bytes seal(const uint8_t *key, const uint8_t *in)
{
    Bytes o(16);
    int n = 0;
    EVP_CIPHER_CTX *c = EVP_CIPHER_CTX_new();
    EVP_EncryptInit_ex(c, EVP_aes_128_ecb(), nullptr, key, nullptr);
    EVP_CIPHER_CTX_set_padding(c, 0);
    EVP_EncryptUpdate(c, o.data(), &n, in, 16);
    EVP_CIPHER_CTX_free(c);
    return o;
}

static void adverts()
{
    // The Bluetooth core specification's own example (Vol 3 Part H, D.7): hash 0dfbaa of 708194
    Bytes irk = hex("ec0234a357c8ad05341010a60a397d9b");
    std::reverse(irk.begin(), irk.end());
    CHECK(isFrom("70:81:94:0D:FB:AA", irk));
    CHECK(!isFrom("70:81:94:0D:FB:AB", irk) && !isFrom("C0:81:94:0D:FB:AA", irk) && !isFrom("", irk) && !isFrom("70:81:94:0D:FB:AA", hex("00")));
    const Bytes key = hex("000102030405060708090a0b0c0d0e0f");
    uint8_t plain[16] = {0x99, 82, 79 | 0x80, 46};
    Bytes d = hex("07 19 01 24 20 75 88 94 31 00 00");      // the left one is first and in the case, the lid open
    for (uint8_t b : seal(key.data(), plain)) d.push_back(b);
    const auto a = readAdvert(d);
    CHECK(a && a->product == 0x2024 && a->lid == Advert::Open && a->lidCount == 1 && a->leftFirst && a->inCase && a->busy == Advert::Free);
    const auto c = openAdvert(*a, key, false);
    CHECK(c && c->left.level == 82 && c->right.level == 79 && c->right.charging && !c->left.charging && c->box.level == 46);
    CHECK(!openAdvert(*a, hex("00"), false));
    d[8] = 0x39;
    CHECK(readAdvert(d)->lid == Advert::Closed);
    d[5] = 0x35;
    CHECK(readAdvert(d)->lid == Advert::Unknown);            // out of the case it can't know
    d[10] = 0x06;
    CHECK(readAdvert(d)->busy == Advert::Call);
    const auto pair = readAdvert(hex("07 19 00 24 20 55 aa b4 31 00 00"));
    CHECK(pair && pair->pairing && pair->product == 0x2024);
    CHECK(!readAdvert(hex("10 05 01 02")) && !readAdvert({}) && !readAdvert(View(d).first(26)));
}

static void wearing()
{
    WearRule r;
    using W = WearRule;
    CHECK(r.worn(2, false, true, true) == W::Nothing);            // told the first time
    CHECK(r.worn(1, false, true, true) == W::Pause);
    r.playingChanged(false);                                      // our own pause
    CHECK(r.paused() && r.worn(2, false, false, true) == W::Resume);
    r.playingChanged(true);
    // paused by the person: never started again
    r.playingChanged(false);
    CHECK(r.worn(1, false, false, true) == W::Nothing && r.worn(2, false, false, true) == W::Nothing);
    // started again by the person while one is out: putting it back changes nothing
    r.playingChanged(true);
    CHECK(r.worn(1, false, true, true) == W::Pause);
    r.playingChanged(false); r.playingChanged(true);
    CHECK(!r.paused() && r.worn(2, false, true, true) == W::Nothing);
    // one out, then the other: the speakers, still paused, and back without starting
    CHECK(r.worn(1, false, true, true) == W::Pause);
    r.playingChanged(false);
    CHECK(r.worn(0, false, false, true) == W::PauseAndLeave);
    CHECK(r.worn(1, false, false, true) == W::Return && r.worn(2, false, false, true) == W::Nothing);
    // both at once
    CHECK(r.worn(0, false, true, true) == W::PauseAndLeave);
    r.playingChanged(false);
    CHECK(r.worn(2, false, false, true) == W::Return);
    // Play anyway
    r.playingChanged(true);
    CHECK(r.worn(1, false, true, true) == W::Pause);
    r.playAnyway();
    CHECK(!r.paused() && r.worn(2, false, true, true) == W::Nothing);
    // switched off
    CHECK(r.worn(1, false, true, false) == W::Nothing);
    // nothing playing and both out: nothing to do
    WearRule q;
    q.worn(2, false, false, true);
    CHECK(q.worn(0, false, false, true) == W::Nothing);
    // a headset goes on when it's put on again
    WearRule h;
    h.worn(2, true, true, true);
    CHECK(h.worn(0, true, true, true) == W::PauseAndLeave);
    h.playingChanged(false);
    CHECK(h.worn(2, true, false, true) == W::Resume);
}

static void otherRules()
{
    LowRule l;
    CHECK(!l.level(50, false, false) && !l.level(11, false, false) && l.level(10, false, false) && !l.level(9, false, false) && !l.level(2, false, false));
    CHECK(!l.level(12, true, false) && l.level(8, false, false));                        // charged a little: another charge
    LowRule m;
    CHECK(!m.level(10, false, true) && m.level(9, false, false) && !m.level(-1, false, false));   // after the call
    using D = LidRule;
    LidRule d;
    CHECK(d.seen(false, true, 1, false, false, false, 1000) == D::Nothing);
    CHECK(d.seen(true, false, 1, false, false, false, 1500) == D::Nothing);              // it doesn't say
    CHECK(d.seen(true, true, 2, false, false, false, 2000) == D::Card && d.seen(true, true, 2, false, false, false, 2500) == D::Nothing);
    d.dismissed();
    CHECK(d.seen(true, true, 2, false, false, false, 3000) == D::Nothing);
    CHECK(d.seen(false, true, 2, false, false, false, 4000) == D::Hide && d.seen(true, true, 3, false, true, false, 5000) == D::Connect);
    LidRule e;
    CHECK(e.seen(true, true, 1, true, true, false, 1000) == D::Nothing);                 // connected already
    LidRule f;
    CHECK(f.seen(true, true, 1, false, true, true, 1000) == D::Nothing);                 // the iPhone plays through them
    TryRule t;
    CHECK(t.next() == -1);
    t.lost(false);
    CHECK(t.next() == 3 && t.next() == 15 && t.next() == 60 && t.next() == -1);
    t.lost(true);
    CHECK(t.next() == -1);
}

// Anything at all may come over the air: nothing of it may read past its end
static void noiseOnTheLine()
{
    std::mt19937 rng(20261220);
    const auto any = [&rng](size_t n) { Bytes b(n); for (uint8_t &c : b) c = uint8_t(rng()); return b; };
    for (int round = 0; round < 60000; ++round) {
        static Seen<AppleTalk> a(*airpods(0x2024));
        Bytes b = any(rng() % 80);
        if (b.size() >= 6 && round % 4) { b[0] = b[2] = 4; b[1] = b[3] = b[5] = 0; static const uint8_t ops[] = {4, 6, 9, 0x1d, 0x31, 0x19, 0x58, 0x4b, 0x0e, 0x55, 0x2e, 0x11}; b[4] = ops[rng() % 12]; }
        a.talk.feed(b);
        a.sent.clear(); a.events.clear(); a.sound.clear();
        const Bytes ad = any(rng() % 40);
        if (const auto x = readAdvert(ad)) openAdvert(*x, any(16), rng() & 1);
        isFrom("70:81:94:0D:FB:AA", any(rng() % 20));
    }
    for (int m = GBuds; m <= GBudsOn; ++m) {
        Seen<GalaxyTalk> g(*galaxy(m));
        static const uint8_t ids[] = {96, 97, 119, 129, 132, 145, 147, 155, 41, 38, 66};
        for (int round = 0; round < 4000; ++round) {
            Bytes b = GalaxyTalk::frame(m, ids[rng() % 11], any(rng() % 70), true);
            if (round % 5 == 0) b.resize(rng() % (b.size() + 1));
            g.talk.feed(b);
            if (round % 7 == 0) g.talk.feed(any(rng() % 30));
            g.sent.clear(); g.events.clear();
            const State &t = g.talk.state();
            if (t.left.level > 100 || t.right.level > 100 || t.box.level > 100) { CHECK(false); return; }
        }
    }
    CHECK(true);
}

int main()
{
    models(); anyMake(); appleHello(); appleSettings(); appleNoiseAnswer(); appleTalking(); appleShown(); appleInfo(); appleMic(); appleOthers(); galaxyFrames(); galaxyTalk(); galaxyOthers(); adverts(); wearing(); otherRules(); noiseOnTheLine();
    std::printf("%d passed, %d failed\n", passed, failed);
    return failed ? 1 : 0;
}
