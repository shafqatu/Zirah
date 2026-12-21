#include "galaxy.h"

#include <algorithm>

namespace earbuds
{
namespace
{
constexpr size_t kLongest = 1024;     // a message's length has ten bits

Place place(int v) { return v == 1 ? Place::Ear : v == 2 ? Place::Out : v == 3 || v == 4 ? Place::Case : Place::Away; }
Charge level(int v, Place p, const Charge &was)
{
    // A bud that isn't connected says 0: what it last had stays
    if (v > 100 || (v == 0 && p == Place::Away)) return was;
    return {v, false};
}
// The content's byte at i, or -1 past its end: older firmware sends less
int at(View b, size_t i) { return i < b.size() ? b[i] : -1; }
int flag(View b, size_t i) { const int v = at(b, i); return v == 1 ? 1 : v == 0 ? 0 : -1; }

// Buds4: a bit for each mode, its own order
int cycleFromNew(int v) { return (v & 1 ? kCycleOpen : 0) | (v & 2 ? kCycleAdaptive : 0) | (v & 4 ? kCycleOff : 0) | (v & 8 ? kCycleCancel : 0); }
int cycleToNew(int v) { return (v & kCycleOpen ? 1 : 0) | (v & kCycleAdaptive ? 2 : 0) | (v & kCycleOff ? 4 : 0) | (v & kCycleCancel ? 8 : 0); }
int cycleFromOld(int v) { return (v & 1 ? kCycleOff : 0) | (v & 2 ? kCycleOpen : 0) | (v & 4 ? kCycleCancel : 0); }
}

uint16_t galaxyCheck(View b)
{
    uint16_t crc = 0;
    for (uint8_t c : b) {
        crc = uint16_t(crc ^ c << 8);
        for (int i = 0; i < 8; ++i) crc = uint16_t(crc & 0x8000 ? crc << 1 ^ 0x1021 : crc << 1);
    }
    return crc;
}

Bytes GalaxyTalk::frame(int model, uint8_t id, View content, bool answer)
{
    const bool old = model == GBuds;
    const size_t size = content.size() + 3;
    Bytes b{uint8_t(old ? 0xfe : 0xfd)};
    if (old) { b.push_back(answer ? 1 : 0); b.push_back(uint8_t(size)); }
    else { b.push_back(uint8_t(size)); b.push_back(uint8_t((size >> 8 & 3) | (answer ? 0x10 : 0))); }
    Bytes checked{id};
    checked.insert(checked.end(), content.begin(), content.end());
    const uint16_t crc = galaxyCheck(checked);
    b.insert(b.end(), checked.begin(), checked.end());
    b.push_back(uint8_t(crc));
    b.push_back(uint8_t(crc >> 8));
    b.push_back(uint8_t(old ? 0xee : 0xdd));
    return b;
}

GalaxyTalk::GalaxyTalk(const Model &model) : m_model(model.samsung)
{
    m_state.brand = Brand::Samsung;
    m_state.model = model.name;
    m_state.can = model.can;
}

// They speak first: the long status comes as soon as the channel is open
void GalaxyTalk::start() { m_in.clear(); }

void GalaxyTalk::feed(View bytes)
{
    m_in.insert(m_in.end(), bytes.begin(), bytes.end());
    const bool old = m_model == GBuds;
    const uint8_t som = old ? 0xfe : 0xfd, eom = old ? 0xee : 0xdd;
    size_t from = 0;
    while (true) {
        while (from < m_in.size() && m_in[from] != som) ++from;
        if (m_in.size() - from < 7) break;
        const size_t size = old ? m_in[from + 2] : size_t(m_in[from + 1] | m_in[from + 2] << 8) & 0x3ff;
        const bool piece = !old && (m_in[from + 2] & 0x20);      // part of a longer message (firmware, logs): nothing here needs one
        const size_t whole = size + 4;
        if (size < 3) { ++from; continue; }
        if (m_in.size() - from < whole) {
            if (m_in.size() - from > kLongest + 8) { ++from; continue; }
            break;                                               // the rest is still on its way
        }
        const uint8_t *p = m_in.data() + from;
        const View checked(p + 3, size - 2);
        const uint16_t crc = uint16_t(p[3 + size - 2] | p[3 + size - 1] << 8);
        if (p[whole - 1] != eom || galaxyCheck(checked) != crc) { ++from; continue; }
        if (!piece) {
            const Bytes content(checked.begin() + 1, checked.end());
            message(checked[0], content);
        }
        from += whole;
    }
    m_in.erase(m_in.begin(), m_in.begin() + long(std::min(from, m_in.size())));
    if (m_in.size() > 4 * kLongest) m_in.clear();
}

void GalaxyTalk::message(uint8_t id, View b)
{
    Set &s = m_state.set;
    switch (id) {
    case ExtendedStatus: onExtended(b); return;
    case Status: onStatus(b); return;
    case NoiseUpdate:
        if (!b.empty() && b[0] <= 3) { static const Noise n[] = {Noise::Off, Noise::Cancel, Noise::Open, Noise::Adaptive}; s.noise = n[b[0]]; tell(); }
        return;
    case AmbientUpdate:
        if (!b.empty()) { s.noise = b[0] ? Noise::Open : Noise::Off; tell(); }
        return;
    case ReductionUpdate:
        if (!b.empty()) { s.noise = b[0] ? Noise::Cancel : Noise::Off; tell(); }
        return;
    case AmbientVolume:
        if (!b.empty() && b[0] <= m_state.can.ambientMax) { s.ambient = b[0]; tell(); }
        return;
    case TouchUpdate:
        if (!b.empty() && m_state.can.touchLock) { s.touch = b[0] ? 0 : 1; tell(); }
        return;
    case HeldOther: {
        // Held where holding was given to the computer. Buds3 say the side, the others the setting
        if (b.empty()) return;
        const bool left = b[0] == 5 || (m_model >= GBuds3 && m_model <= GBuds3Fe && b[0] == 1);
        say(Event::HeldForAsk, left ? Side::Left : Side::Right);
        return;
    }
    case SerialNumbers:
        if (b.size() >= 22) {
            const auto text = [&b](size_t i) { std::string t; for (uint8_t c : b.subspan(i, 11)) if (c > 0x20 && c < 0x7f) t.push_back(char(c)); return t; };
            m_state.serials = {std::string(), text(0), text(11)};
            tell();
        }
        return;
    case GetAll: onAll(b); return;
    default: return;
    }
}

void GalaxyTalk::places(uint8_t b)
{
    if (m_model == GBuds) {
        m_state.atLeft = b & 0x10 ? Place::Ear : Place::Out;
        m_state.atRight = b & 0x01 ? Place::Ear : Place::Out;
        return;
    }
    m_state.atLeft = place(b >> 4);
    m_state.atRight = place(b & 15);
}

void GalaxyTalk::charging(uint8_t b)
{
    m_state.left.charging = b & 0x10;
    m_state.right.charging = b & 0x04;
    m_state.box.charging = b & 0x01;
}

void GalaxyTalk::onStatus(View b)
{
    if (b.size() < 6) return;
    places(b[5]);
    m_state.left = level(b[1], m_state.atLeft, m_state.left);
    m_state.right = level(b[2], m_state.atRight, m_state.right);
    if (m_model >= GBudsPlus) {
        if (const int c = at(b, 6); c > 0 && c <= 100) m_state.box = {c, false};
        const bool says = m_model == GBuds2 ? m_revision >= 10 : m_model == GBuds2Pro ? m_revision >= 11 : m_model >= GBudsFe;
        if (says && b.size() > 7) charging(b[7]);
    }
    tell();
}

Hold GalaxyTalk::holdFrom(uint8_t c) const
{
    if (c == 5 || c == 6) return Hold::Ask;
    if (c == (m_model == GBuds ? 3 : 2)) return Hold::Noise;
    if (c == (m_model == GBuds ? 2 : 3)) return Hold::Volume;
    return Hold::Other;
}

uint8_t GalaxyTalk::holdCode(Hold h, bool left) const
{
    if (h == Hold::Ask) return left ? 5 : 6;
    if (h == Hold::Volume) return m_model == GBuds ? 2 : 3;
    return m_model == GBuds ? 3 : 2;
}

void GalaxyTalk::onExtended(View b)
{
    if (b.size() < 12) return;
    Set &s = m_state.set;
    m_revision = b[0];
    m_state.can = galaxyCan(m_model, m_revision);
    places(b[6]);
    m_state.left = level(b[2], m_state.atLeft, m_state.left);
    m_state.right = level(b[3], m_state.atRight, m_state.right);
    const auto options = [&](int v) {
        if (v < 0) return;
        m_optionLeft = uint8_t(v >> 4 & 15);
        m_optionRight = uint8_t(v & 15);
        s.holdLeft = holdFrom(m_optionLeft);
        s.holdRight = holdFrom(m_optionRight);
    };
    const auto inverted = [&](size_t i) { const int v = at(b, i); return v < 0 ? -1 : v == 0 ? 1 : 0; };
    if (m_model == GBuds) {
        s.noise = b[7] ? Noise::Open : Noise::Off;
        s.ambient = std::min<int>(b[9], m_state.can.ambientMax);
        s.equalizer = b[10] ? b[11] % 5 + 1 : 0;
        if (b.size() > 13) {                      // (older firmware packs the lock and the option together)
            s.touch = at(b, 12) ? 0 : 1;
            options(at(b, 13));
            s.seamless = inverted(14);
        } else {
            s.touch = at(b, 12) > 15 ? 0 : 1;
            options((at(b, 12) & 15) * 17);
            s.seamless = inverted(13);
        }
    } else {
        if (b[7] > 0 && b[7] <= 100) m_state.box = {b[7], false};
        if (m_model == GBudsPlus) {
            s.noise = b[8] ? Noise::Open : Noise::Off;
            s.ambient = std::min<int>(b[9], m_state.can.ambientMax);
            s.equalizer = b[11] <= 5 ? b[11] : 0;
            s.touch = at(b, 12) ? 0 : 1;
            options(at(b, 13));
            if (m_revision >= 11) s.seamless = inverted(21);
        } else {
            s.equalizer = b[9] <= 5 ? b[9] : 0;
            m_touch = b[10];
            const bool bits = m_model >= GBuds2 && !(m_model == GBuds2 && m_revision < 4);
            if (m_state.can.touchLock) s.touch = bits ? (b[10] & 0x80 ? 1 : 0) : b[10] == 1 ? 0 : 1;
            if (m_model != GBudsOn) options(b[11]);
            if (m_model == GBudsLive) s.noise = at(b, 12) == 1 ? Noise::Cancel : Noise::Off;
            else if (m_state.can.noise) {
                const int v = at(b, 12);
                if (v >= 0 && v <= 3) s.noise = v == 0 ? Noise::Off : v == 1 ? Noise::Cancel : v == 2 ? Noise::Open : Noise::Adaptive;
            }
            if (m_state.can.seamless) s.seamless = inverted(19);
            if (m_state.can.noise && m_model != GBudsLive) {
                if (const int v = at(b, 21); v >= 0) s.cycle = m_state.can.adaptive ? cycleFromNew(v & 15) : cycleFromOld(v & 15);
                if (const int v = at(b, 23); v >= 0 && m_state.can.ambientMax) s.ambient = std::min(v, m_state.can.ambientMax);
                if (m_state.can.strength) s.strength = flag(b, 24);
                if (m_state.can.conversation) s.conversation = flag(b, 26);
                s.oneBud = m_model == GBudsPro ? (m_revision >= 8 ? flag(b, 32) : -1) : m_model == GBuds2 && m_revision < 3 ? -1 : flag(b, 28);
            }
            if (m_state.can.personal) s.personal = flag(b, 50);
            const int charge = m_model == GBuds2 ? (m_revision >= 10 ? 36 : -1) : m_model == GBuds2Pro ? (m_revision >= 11 ? 43 : -1)
                             : m_model == GBuds3 || m_model == GBuds3Pro ? 42 : m_model >= GBudsFe ? 43 : -1;
            if (charge > 0 && b.size() > size_t(charge)) charging(b[size_t(charge)]);
        }
    }
    if (!m_toldReady) {
        m_toldReady = true;
        m_state.ready = true;
        // Who manages them now: not a Samsung phone (1 would say it is)
        request(ManagerInfo, {1, 2, 34});
        request(GetAll);
        say(Event::Ready);
    }
    tell();
}

void GalaxyTalk::onAll(View b)
{
    // The firmware's version. Since Buds3 it's there in words; before, packed into three bytes
    static const char kYear[] = "OPQRSTUVWXYZ", kMonth[] = "ABCDEFGHIJKL", kRelease[] = "0123456789ABCDEFGHIJKLMNOPQRSTUVWXYZ";
    static const char *const kPrefix[] = {"", "R170", "R175", "R180", "R190", "R177", "R510", "R400N", "R410"};
    if (m_model >= GBuds3) {
        if (b.size() < 22) return;
        std::string v;
        for (uint8_t c : b.subspan(2, 20)) if (c > 0x20 && c < 0x7f) v.push_back(char(c));
        m_state.firmware = v;
        // It starts with the model's number: R630XXU0AYA1
        if (const size_t n = v.find("XX"); n != std::string::npos && n <= 6) m_state.number = "SM-" + v.substr(0, n);
        tell();
        return;
    }
    const size_t i = m_model == GBuds ? 1 : 2;
    if (b.size() < i + 3) return;
    const int year = b[i + 1] >> 4, month = b[i + 1] & 15, release = b[i + 2];
    if (year >= 12 || month >= 12 || release >= 36) return;
    m_state.number = std::string("SM-") + kPrefix[m_model];
    m_state.firmware = std::string(kPrefix[m_model]) + "XX" + (m_model == GBuds || (b[i] & 1) ? "U" : "E") + "0A" + kYear[year] + kMonth[month] + kRelease[release];
    tell();
}

void GalaxyTalk::sendTouch()
{
    const bool on = m_state.set.touch != 0;
    if (m_model < GBuds2 || (m_model == GBuds2 && m_revision < 4)) { request(TouchLock, {uint8_t(on ? 0 : 1)}); return; }
    // The lock and every touch by itself go together: the others stay as they were
    const auto bit = [this](int n) { return uint8_t(m_touch >> n & 1); };
    Bytes b{uint8_t(on), bit(3), bit(2), bit(1), bit(0)};
    if (!(m_model == GBuds2 && m_revision < 7)) { b.push_back(bit(4)); b.push_back(bit(5)); }
    request(TouchLock, std::move(b));
}

bool GalaxyTalk::set(std::string_view key, int v)
{
    Set &s = m_state.set;
    const Can &c = m_state.can;
    const auto flagOf = [&](bool can, uint8_t id, int &field, bool turned = false) {
        if (!can || (v != 0 && v != 1)) return false;
        request(id, {uint8_t(turned ? 1 - v : v)});
        field = v;
        return true;
    };
    bool ok = false;
    if (key == "noise") {
        const Noise n = Noise(v);
        if (!c.noise || v < 0 || v > 3 || (n == Noise::Cancel && !c.cancel) || (n == Noise::Open && !c.open) || (n == Noise::Adaptive && !c.adaptive)) return false;
        if (m_model == GBuds || m_model == GBudsPlus) request(SetAmbient, {uint8_t(n == Noise::Open)});
        else if (m_model == GBudsLive) request(SetReduction, {uint8_t(n == Noise::Cancel)});
        else request(SetNoise, {uint8_t(v)});              // (Off 0, Cancel 1, Open 2, Adaptive 3: the same numbers)
        s.noise = n;
        ok = true;
    } else if (key == "ambient") {
        if (v < 0 || v > c.ambientMax || !c.ambientMax) return false;
        request(AmbientVolume, {uint8_t(v)});
        s.ambient = v;
        ok = true;
    } else if (key == "strength") ok = flagOf(c.strength, SetStrength, s.strength);
    else if (key == "conversation") ok = flagOf(c.conversation, SetConversation, s.conversation);
    else if (key == "personal") ok = flagOf(c.personal, AdaptiveVolume, s.personal);
    else if (key == "seamless") ok = flagOf(c.seamless, Seamless, s.seamless, true);
    else if (key == "equalizer") {
        if (!c.equalizer || v < 0 || v > 5) return false;
        if (m_model == GBuds) request(SetEqualizer, {uint8_t(v ? 1 : 0), uint8_t((v ? v - 1 : 0) + 5)});
        else request(SetEqualizer, {uint8_t(v)});
        s.equalizer = v;
        ok = true;
    } else if (key == "touch") {
        if (!c.touchLock || (v != 0 && v != 1)) return false;
        s.touch = v;
        sendTouch();
        ok = true;
    } else if (key == "holdLeft" || key == "holdRight") {
        const Hold h = Hold(v);
        if (!c.hold || (h != Hold::Noise && h != Hold::Ask && h != Hold::Volume) || (h == Hold::Noise && !c.noise)) return false;
        const bool left = key == "holdLeft";
        (left ? m_optionLeft : m_optionRight) = holdCode(h, left);
        (left ? s.holdLeft : s.holdRight) = h;
        request(TouchOption, {m_optionLeft, m_optionRight});
        ok = true;
    } else if (key == "cycle") {
        const int all = kCycleOff | kCycleCancel | kCycleOpen | (c.adaptive ? kCycleAdaptive : 0);
        if (!c.cycle || (v & ~all) || v <= 0 || !(v & (v - 1))) return false;
        const int n = (v & 1) + (v >> 1 & 1) + (v >> 2 & 1) + (v >> 3 & 1);
        if (c.cyclePair && n != 2) return false;
        const uint8_t off = v & kCycleOff ? 1 : 0, cancel = v & kCycleCancel ? 1 : 0, open = v & kCycleOpen ? 1 : 0;
        if (c.adaptive) request(HoldCycle, {uint8_t(cycleToNew(v)), uint8_t(cycleToNew(v))});
        else if (m_model >= GBuds3) { const uint8_t one = uint8_t(cancel * 8 + (off ? 4 : 0)); request(HoldCycle, {one, one}); }
        else {
            Bytes b{cancel, open, off};
            if (m_model != GBudsPro || m_revision >= 8) if (m_model != GBuds2 || m_revision >= 5) b.insert(b.end(), {cancel, open, off});
            request(HoldCycle, std::move(b));
        }
        s.cycle = v;
        ok = true;
    }
    if (ok) tell();
    return ok;
}

bool GalaxyTalk::beep(bool on)
{
    // Loud: never into an ear
    if (on && (m_state.atLeft == Place::Ear || m_state.atRight == Place::Ear)) return false;
    request(on ? FindStart : FindStop);
    return true;
}
}
