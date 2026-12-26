#include "apple.h"

#include <algorithm>

namespace earbuds
{
namespace
{
const Bytes kHello{0x00, 0x00, 0x04, 0x00, 0x01, 0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
const Bytes kFeatures{0x04, 0x00, 0x04, 0x00, 0x4d, 0x00, 0xd7, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00};
const Bytes kTellMe{0x04, 0x00, 0x04, 0x00, 0x0f, 0x00, 0xff, 0xff, 0xff, 0xff, 0xff};
const Bytes kAskKeys{0x04, 0x00, 0x04, 0x00, 0x30, 0x00, 0x05, 0x00};
const Bytes kMicStart{0x04, 0x00, 0x04, 0x00, 0x58, 0x00, 0x00, 0x00, 0x09, 0x00, 0x00, 0x01, 0x82, 0x00, 0x00, 0x00, 0x04, 0x96, 0x00};
const Bytes kMicStop{0x04, 0x00, 0x04, 0x00, 0x58, 0x00, 0x00, 0x00, 0x02, 0x00, 0x03, 0x01};
// How long an answer may take, in milliseconds
constexpr int kWaitAnswer = 1500;

// The settings' numbers
enum Id : uint8_t {
    MicSide = 0x01, Owns = 0x06, NoiseMode = 0x0d, HoldMode = 0x16, PressSpeed = 0x17, HoldTime = 0x18, Cycle = 0x1a, OneBud = 0x1b, ToneVolume = 0x1f,
    SwipeVolume = 0x25, PersonalVolume = 0x26, Conversation = 0x28, NoiseLevel = 0x2e, AllowOff = 0x34, Sleep = 0x35, RawPresses = 0x39
};
constexpr uint8_t kHoldNoise = 0x01, kHoldSiri = 0x05, kRawLong = 0x08;

bool begins(View b, std::initializer_list<uint8_t> p) { return b.size() >= p.size() && std::equal(p.begin(), p.end(), b.begin()); }
int onOff(uint8_t v) { return v == 1 ? 1 : v == 2 ? 0 : -1; }

Place place(uint8_t v) { return v == 0 ? Place::Ear : v == 1 ? Place::Out : v == 2 ? Place::Case : Place::Away; }

std::string address(View six, bool backwards)
{
    static const char *d = "0123456789ABCDEF";
    std::string a;
    for (size_t i = 0; i < 6; ++i) {
        const uint8_t b = six[backwards ? 5 - i : i];
        if (i) a += ':';
        a += d[b >> 4];
        a += d[b & 15];
    }
    return a;
}

// Words it says about itself: what isn't text is left out, and never at any length
std::string words(View b)
{
    std::string s;
    for (uint8_t c : b) {
        if (s.size() >= 248) break;
        if (c >= 0x20 && c != 0x7f) s.push_back(char(c));
    }
    return s;
}
}

AppleTalk::AppleTalk(const Model &model)
{
    m_state.brand = Brand::Apple;
    m_state.model = model.name;
    m_state.can = model.can;
    limits();
}

// Holding for Ask Zirah only on AirPods that know the setting for it
void AppleTalk::limits() { m_state.can.ask = m_state.can.ask && m_passesPresses; }

void AppleTalk::start()
{
    m_step = Hello;
    out(kHello);
}

void AppleTalk::control(uint8_t id, uint8_t a, uint8_t b) { out({0x04, 0x00, 0x04, 0x00, 0x09, 0x00, id, a, b, 0x00, 0x00}); }

void AppleTalk::feed(View p)
{
    // Each of our first three packets goes out when the one before was answered. The
    // answer to the second (0x2b) is known from AirPods Pro 2 only: the third goes out
    // anyway if it doesn't come (woken), or nothing would ever report
    if (m_step == Hello && begins(p, {0x01, 0x00, 0x04, 0x00})) { m_step = Features; out(kFeatures); later(kWaitAnswer, TellMe); return; }
    if (!begins(p, {0x04, 0x00, 0x04, 0x00}) || p.size() < 6) return;
    const int op = p[4] | p[5] << 8;
    const View body = p.subspan(6);
    if (m_step != Done && op == 0x2b) { m_step = Done; out(kTellMe); return; }
    switch (op) {
    case 0x04: onBattery(body); break;
    case 0x06: onEars(body); break;
    case 0x09: onControl(body); break;
    case 0x1d: onInfo(body); break;
    case 0x31: onKeys(body); break;
    case 0x19: onStem(body); break;
    case 0x58: onMic(body); break;
    case 0x4b:
        // 02 00 01 and a level, as LibrePods wrote it down: 1, 2 the wearer speaks; 3 they
        // stopped, so the music comes back; 4 to 7 on its way; 8, 9 as before. Each report of
        // speaking is passed on (the service keeps the music quiet while they come); bytes after
        // the level, as newer firmware may add, don't matter
        if (begins(body, {0x02, 0x00, 0x01}) && body.size() >= 4) {
            const int v = body[3];
            if (v == 1 || v == 2) { m_talking = true; say(Event::TalkStarted, Side::Both, {}, v); }
            else if (v >= 3 && v <= 9 && m_talking) { m_talking = false; say(Event::TalkEnded, Side::Both, {}, v); }
        }
        break;
    case 0x0e:
        // Whose sound plays: six bytes of address (backwards) and what kind; the
        // last one also says whether the microphone's stream runs
        if (body.size() == 7) {
            if (body[6] == 0x22) say(Event::MicRunning);
            else if (body[6] <= 2) say(Event::Source, Side::Both, address(body.first(6), true), body[6]);
        }
        break;
    case 0x2e: onOthers(body); break;
    case 0x11: {
        // Passed on from another Apple device: who, how long, and a dictionary.
        // Only one of its keys matters here, so it's looked for and nothing is taken apart
        if (body.size() < 8) break;
        static const std::string key = "audioRoutingSetOwnershipToFalse";
        const View words = body.subspan(8);
        if (std::search(words.begin(), words.end(), key.begin(), key.end()) != words.end()) say(Event::GiveUp, Side::Both, address(body.first(6), true));
        break;
    }
    case 0x55:
        if (begins(body, {0x01, 0x01, 0x00}) && body.size() == 4) {
            if (body[3] == 0x32) say(Event::MicRunning);
            else if (body[3] == 0x19) say(Event::MicStopped);
        }
        break;
    default: break;
    }
}

void AppleTalk::onBattery(View b)
{
    if (b.empty()) return;
    const size_t n = b[0];
    if (n > 4 || b.size() < 1 + n * 5) return;
    Side first = Side::Both;
    for (size_t i = 0; i < n; ++i) {
        const uint8_t part = b[1 + i * 5], level = b[3 + i * 5], status = b[4 + i * 5];
        if (first == Side::Both) first = part == 4 ? Side::Left : part == 2 ? Side::Right : Side::Both;
        if (status == 4 || level > 100) continue;       // not connected now: the last reading stays
        const Charge c{level, status == 1};
        if (part == 4) m_state.left = c;
        else if (part == 2) m_state.right = c;
        else if (part == 8) m_state.box = c;
        else if (part == 1) m_state.one = c;
    }
    if (first != Side::Both && first != m_first) { m_first = first; placeEars(); }
    if (!m_toldReady) {
        // The first battery report: everything before it was answered
        m_toldReady = true;
        m_state.ready = true;
        say(Event::Ready);
    }
    tell();
}

void AppleTalk::onEars(View b)
{
    if (b.size() < 2) return;
    m_ear1 = place(b[0]);
    m_ear2 = place(b[1]);
    placeEars();
    tell();
}

void AppleTalk::placeEars()
{
    if (m_state.can.headset) { m_state.atLeft = m_state.atRight = m_ear1; return; }
    const bool right = m_first == Side::Right;
    m_state.atLeft = right ? m_ear2 : m_ear1;
    m_state.atRight = right ? m_ear1 : m_ear2;
}

void AppleTalk::onControl(View b)
{
    if (b.size() < 2) return;
    Set &s = m_state.set;
    const uint8_t v = b[1], w = b.size() > 2 ? b[2] : 0;
    switch (b[0]) {
    case NoiseMode:
        if (v < 1 || v > 4) return;
        // Their word, also when it isn't what was asked for (a mode they don't take)
        s.noise = m_noiseHeard = Noise(v - 1);
        m_noiseAsked = false;
        break;
    case NoiseLevel: if (v <= 100) s.level = v; break;
    case Conversation: s.conversation = onOff(v); break;
    case PersonalVolume: s.personal = onOff(v); break;
    case ToneVolume: if (v <= 100) s.tone = v; break;
    case Sleep: s.sleep = onOff(v); break;
    case PressSpeed: if (v <= 2) s.press = v; break;
    case HoldTime: if (v <= 2) s.holdTime = v; break;
    case SwipeVolume: s.swipe = onOff(v); break;
    case MicSide: if (v <= 2) s.micSide = v; break;
    case AllowOff: s.allowOff = onOff(v); break;
    case OneBud: s.oneBud = onOff(v); break;
    case Cycle: if (v && v < 16) s.cycle = v; break;
    case HoldMode:
        // The right one first. Siri there is Ask Zirah here
        if (v == kHoldNoise || v == kHoldSiri) s.holdRight = v == kHoldSiri ? Hold::Ask : Hold::Noise;
        if (w == kHoldNoise || w == kHoldSiri) s.holdLeft = w == kHoldSiri ? Hold::Ask : Hold::Noise;
        break;
    case RawPresses:
        if (m_passesPresses) return;
        m_passesPresses = true;
        if (const auto m = airpodsByNumber(m_state.number)) m_state.can.ask = m->can.ask;
        else m_state.can.ask = m_state.can.adaptive;
        break;
    case Owns: say(v == 1 ? Event::OwnerHere : Event::OwnerElsewhere); break;
    default: return;
    }
    tell();
}

void AppleTalk::onInfo(View b)
{
    // Five bytes nobody has explained, then words with a zero after each: name,
    // model, maker, serial, version, version, 1.0.0, updater, left serial, right serial …
    if (b.size() < 6) return;
    std::vector<std::string> w;
    size_t from = 5;
    for (size_t i = 5; i <= b.size() && w.size() < 10; ++i)
        if (i == b.size() || b[i] == 0) { w.push_back(words(b.subspan(from, i - from))); from = i + 1; }
    const auto at = [&w](size_t i) { return i < w.size() ? w[i] : std::string(); };
    m_state.name = at(0);
    m_state.number = at(1);
    m_state.serials = {at(3), at(8), at(9)};
    m_state.firmware = at(4);
    if (const auto m = airpodsByNumber(at(1))) { m_state.model = m->name; m_state.can = m->can; limits(); }
    if (m_irk.empty()) out(kAskKeys);
    tell();
}

void AppleTalk::onKeys(View b)
{
    if (b.empty()) return;
    size_t at = 1;
    for (int i = 0; i < b[0] && i < 4 && at + 4 <= b.size(); ++i) {
        const uint8_t tag = b[at];
        const size_t len = size_t(b[at + 1]) << 8 | b[at + 2];
        at += 4;
        if (len != 16 || at + len > b.size()) return;
        const Bytes key(b.begin() + long(at), b.begin() + long(at + len));
        if (tag == 1) m_irk = key;
        else if (tag == 4) m_enc = key;
        at += len;
    }
    if (!m_irk.empty()) say(Event::Keys);
}

Noise AppleTalk::nextNoise() const
{
    const int mask = m_state.set.cycle > 0 ? m_state.set.cycle : kCycleCancel | kCycleOpen | (m_state.can.adaptive ? kCycleAdaptive : 0);
    static const Noise order[] = {Noise::Off, Noise::Cancel, Noise::Open, Noise::Adaptive};
    static const int bit[] = {kCycleOff, kCycleCancel, kCycleOpen, kCycleAdaptive};
    int at = 0;
    for (int i = 0; i < 4; ++i) if (order[i] == m_state.set.noise) at = i;
    for (int i = 1; i <= 4; ++i) if (mask & bit[(at + i) % 4]) return order[(at + i) % 4];
    return Noise::Cancel;
}

void AppleTalk::onStem(View b)
{
    // Raw presses: 5 once, 6 twice, 7 three times, 8 held; 1 left, 2 right. Only
    // holding is asked for (RawPresses), and only while one side means Ask Zirah
    if (b.size() < 2 || b[0] != 8) return;
    const Side side = b[1] == 1 ? Side::Left : Side::Right;
    if ((side == Side::Left ? m_state.set.holdLeft : m_state.set.holdRight) == Hold::Ask) say(Event::HeldForAsk, side);
    else set("noise", int(nextNoise()));
}

void AppleTalk::onMic(View b)
{
    // 01 00, fourteen bytes nobody has explained, then pieces: a clock (4), a length (1), the sound
    if (!begins(b, {0x01, 0x00}) || b.size() < 16) return;
    size_t at = 16;
    for (int i = 0; i < 8 && at + 5 <= b.size(); ++i) {
        const size_t len = b[at + 4];
        at += 5;
        if (at + len > b.size()) return;
        if (audio && len) audio(b.subspan(at, len));
        at += len;
    }
}

void AppleTalk::mic(bool on) { out(on ? kMicStart : kMicStop); }

void AppleTalk::woken(int what)
{
    if (what == TellMe && m_step == Features) { m_step = Done; out(kTellMe); return; }
    // (the last of several asks counts: each one waits as long)
    if (what != NoiseSure || m_noiseWaits == 0 || --m_noiseWaits > 0 || !m_noiseAsked) return;
    m_noiseAsked = false;
    if (m_state.set.noise == m_noiseHeard) return;
    m_state.set.noise = m_noiseHeard;
    tell();
}

std::string AppleTalk::shown(View p)
{
    static const char *d = "0123456789abcdef";
    const auto bytes = [](View b) {
        std::string s;
        for (size_t i = 0; i < b.size() && i < 32; ++i) {
            if (i) s += ' ';
            s += d[b[i] >> 4];
            s += d[b[i] & 15];
        }
        if (b.size() > 32) s += " …";
        return s;
    };
    if (!begins(p, {0x04, 0x00, 0x04, 0x00}) || p.size() < 6) return bytes(p.first(std::min<size_t>(p.size(), 16)));
    const int op = p[4] | p[5] << 8;
    switch (op) {
    // Settings, reports and ours: nothing in them names anyone
    case 0x04: case 0x06: case 0x09: case 0x0f: case 0x19: case 0x4b: case 0x4d: case 0x55: return bytes(p);
    // (said to be about paired devices: its first bytes only)
    case 0x2b: return bytes(p.first(std::min<size_t>(p.size(), 8))) + " (" + std::to_string(p.size()) + " bytes)";
    // Names, serial numbers, keys, addresses, the microphone's sound: left out
    default: return bytes(p.first(6)) + " (" + std::to_string(p.size()) + " bytes, left out)";
    }
}

void AppleTalk::onOthers(View b)
{
    if (b.size() < 3) return;
    m_others.clear();
    for (size_t i = 0, at = 3; i < b[2] && i < 8 && at + 8 <= b.size(); ++i, at += 8) m_others.push_back({address(b.subspan(at, 6), false), b[at + 6] == 2});
    say(Event::Devices);
}

void AppleTalk::sendHolds()
{
    const Set &s = m_state.set;
    const bool l = s.holdLeft == Hold::Ask, r = s.holdRight == Hold::Ask;
    control(HoldMode, r ? kHoldSiri : kHoldNoise, l ? kHoldSiri : kHoldNoise);
    // While a side means Ask Zirah, held presses come to us (and we do the noise for the other side)
    control(RawPresses, l || r ? kRawLong : 0);
}

bool AppleTalk::set(std::string_view key, int v)
{
    Set &s = m_state.set;
    const Can &c = m_state.can;
    const auto flag = [&](bool can, Id id, int &field) {
        if (!can || (v != 0 && v != 1)) return false;
        control(id, v ? 1 : 2);
        field = v;
        return true;
    };
    const auto number = [&](bool can, Id id, int &field, int max) {
        if (!can || v < 0 || v > max) return false;
        control(id, uint8_t(v));
        field = v;
        return true;
    };
    bool ok = false;
    if (key == "noise") {
        if (!c.noise || v < 0 || v > 3 || (v == int(Noise::Adaptive) && !c.adaptive)) return false;
        // Newer firmware leaves Off out until it's allowed
        if (v == int(Noise::Off) && s.allowOff == 0) { control(AllowOff, 1); s.allowOff = 1; }
        control(NoiseMode, uint8_t(v + 1));
        // Shown at once; they answer with the mode they're in, and without an answer it was
        // the one before (woken)
        s.noise = Noise(v);
        m_noiseAsked = true;
        ++m_noiseWaits;
        later(kWaitAnswer * 2, NoiseSure);
        ok = true;
    } else if (key == "level") ok = number(c.level, NoiseLevel, s.level, 100);
    else if (key == "conversation") ok = flag(c.conversation, Conversation, s.conversation);
    else if (key == "personal") ok = flag(c.personal, PersonalVolume, s.personal);
    else if (key == "tone") ok = number(c.tone, ToneVolume, s.tone, 100);
    else if (key == "sleep") ok = flag(c.sleep, Sleep, s.sleep);
    else if (key == "swipe") ok = flag(c.swipe, SwipeVolume, s.swipe);
    else if (key == "press") ok = number(c.speeds, PressSpeed, s.press, 2);
    else if (key == "holdTime") ok = number(c.speeds, HoldTime, s.holdTime, 2);
    else if (key == "micSide") ok = number(c.micSide, MicSide, s.micSide, 2);
    else if (key == "cycle") {
        // Holding has to go between two at least
        const int all = kCycleOff | kCycleCancel | kCycleOpen | (c.adaptive ? kCycleAdaptive : 0);
        if (!c.hold || (v & ~all) || v <= 0 || !(v & (v - 1))) return false;
        if ((v & kCycleOff) && s.allowOff == 0) { control(AllowOff, 1); s.allowOff = 1; }
        control(Cycle, uint8_t(v));
        s.cycle = v;
        ok = true;
    } else if (key == "holdLeft" || key == "holdRight") {
        if (!c.hold || (v != int(Hold::Noise) && !(v == int(Hold::Ask) && c.ask))) return false;
        (key == "holdLeft" ? s.holdLeft : s.holdRight) = Hold(v);
        sendHolds();
        ok = true;
    }
    if (ok) tell();
    return ok;
}

bool AppleTalk::rename(std::string_view name)
{
    if (name.empty() || name.size() > 248) return false;
    for (char ch : name) if (uint8_t(ch) < 0x20 || ch == 0x7f) return false;
    Bytes b{0x04, 0x00, 0x04, 0x00, 0x1a, 0x00, 0x01, uint8_t(name.size()), 0x00};
    b.insert(b.end(), name.begin(), name.end());
    out(std::move(b));
    m_state.name = std::string(name);
    tell();
    return true;
}
}
