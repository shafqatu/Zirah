#include "models.h"

#include <algorithm>
#include <cctype>

namespace earbuds
{
namespace
{
enum Level { Plain, FirstPro, Full };      // what an AirPods model hears and does

Can apple(Level l, bool headset, int stereoMic)
{
    Can c;
    c.headset = headset;
    c.headsetMic = true;
    c.caseBattery = !headset;
    c.ears = true;
    c.rename = true;
    c.switching = true;
    c.micSide = !headset;
    c.noise = c.cancel = c.open = l != Plain;
    c.hold = c.cycle = l != Plain;
    c.ask = l == Full;             // raw presses came with the H2 generation's firmware
    c.speeds = l != Plain;
    c.tone = l != Plain;
    c.adaptive = c.level = c.conversation = c.personal = l == Full;
    c.swipe = l == Full && !headset;
    c.sleep = l == Full && !headset;
    c.stereoMic = stereoMic;
    return c;
}

// pressOnly: stems that are pressed and not stroked (AirPods 4): no volume by a swipe
struct AppleRow { uint16_t product; const char *key, *name, *shape; Level level; bool headset; int mic; bool pressOnly = false; };
// Apple's product numbers (Modalias bluetooth:v004Cp…)
const AppleRow kApple[] = {
    {0x2002, "airpods-1", "AirPods", "stem", Plain, false, 0},
    {0x200F, "airpods-2", "AirPods (2nd generation)", "stem", Plain, false, 0},
    {0x2013, "airpods-3", "AirPods (3rd generation)", "stem", Plain, false, 0},
    {0x200E, "airpods-pro", "AirPods Pro", "stem", FirstPro, false, 0},
    {0x2014, "airpods-pro-2", "AirPods Pro 2", "stem", Full, false, 2},
    {0x2024, "airpods-pro-2-usbc", "AirPods Pro 2 (USB-C)", "stem", Full, false, 2},
    {0x2027, "airpods-pro-3", "AirPods Pro 3", "stem", Full, false, 1},
    {0x2019, "airpods-4", "AirPods 4", "stem", Plain, false, 0},
    {0x201B, "airpods-4-anc", "AirPods 4 (noise cancellation)", "stem", Full, false, 1, true},
    {0x2036, "airpods-5", "AirPods 5", "stem", Full, false, 1},
    {0x2030, "airpods-5-wireless", "AirPods 5", "stem", Full, false, 1},
    {0x200A, "airpods-max", "AirPods Max", "headset", FirstPro, true, 0},
    {0x201F, "airpods-max-usbc", "AirPods Max (USB-C)", "headset", FirstPro, true, 0},
    {0x202D, "airpods-max-2", "AirPods Max 2", "headset", Full, true, 1},
};
struct NumberRow { const char *number; uint16_t product; };
const NumberRow kNumbers[] = {
    {"A1523", 0x2002}, {"A1722", 0x2002}, {"A2031", 0x200F}, {"A2032", 0x200F}, {"A2083", 0x200E}, {"A2084", 0x200E}, {"A2096", 0x200A},
    {"A2564", 0x2013}, {"A2565", 0x2013}, {"A2618", 0x2014}, {"A2619", 0x2014}, {"A2698", 0x2014}, {"A2699", 0x2014}, {"A2931", 0x2014},
    {"A3047", 0x2024}, {"A3048", 0x2024}, {"A3049", 0x2024}, {"A3050", 0x2019}, {"A3053", 0x2019}, {"A3054", 0x2019},
    {"A3055", 0x201B}, {"A3056", 0x201B}, {"A3057", 0x201B}, {"A3063", 0x2027}, {"A3064", 0x2027}, {"A3065", 0x2027}, {"A3184", 0x201F},
    {"A3439", 0x2030}, {"A3440", 0x2030}, {"A3441", 0x2030}, {"A3454", 0x202D}, {"A3531", 0x2036}, {"A3532", 0x2036}, {"A3533", 0x2036},
};

const char *const kSppLegacy = "00001102-0000-1000-8000-00805f9b34fd";
const char *const kSppStandard = "00001101-0000-1000-8000-00805f9b34fb";
const char *const kSppNew = "2e73a4ad-332d-41fc-90e2-16bef06523f2";
// The last four digits of this service say which model and colour it is, also when it was renamed
const char *const kGalaxyIdPrefix = "d908aab5-7a90-4cbe-8641-86a553db";

struct GalaxyRow { int model; const char *key, *name, *shape, *match, *service; int idFrom, idTo; };
// Longer names come first: "Buds2" is inside "Buds2 Pro"
const GalaxyRow kGalaxy[] = {
    {GBuds4Pro, "buds4-pro", "Galaxy Buds4 Pro", "stem", "buds4 pro", kSppNew, 359, 361},
    {GBuds4, "buds4", "Galaxy Buds4", "stem", "buds4", kSppNew, 355, 356},
    {GBuds3Pro, "buds3-pro", "Galaxy Buds3 Pro", "stem", "buds3 pro", kSppNew, 340, 341},
    {GBuds3Fe, "buds3-fe", "Galaxy Buds3 FE", "stem", "buds3 fe", kSppNew, 347, 348},
    {GBuds3, "buds3", "Galaxy Buds3", "stem", "buds3", kSppNew, 333, 334},
    {GBuds2Pro, "buds2-pro", "Galaxy Buds2 Pro", "round", "buds2 pro", kSppNew, 325, 328},
    {GBuds2, "buds2", "Galaxy Buds2", "round", "buds2", kSppNew, 313, 321},
    {GBudsFe, "buds-fe", "Galaxy Buds FE", "round", "buds fe", kSppNew, 330, 331},
    {GBudsCore, "buds-core", "Galaxy Buds Core", "round", "buds core", kSppNew, 322, 323},
    {GBudsOn, "buds-on", "Galaxy Buds On", "round", "buds on", kSppNew, 363, 365},
    {GBudsPro, "buds-pro", "Galaxy Buds Pro", "round", "buds pro", kSppStandard, 298, 301},
    {GBudsLive, "buds-live", "Galaxy Buds Live", "bean", "buds live", kSppStandard, 278, 284},
    {GBudsPlus, "buds-plus", "Galaxy Buds+", "round", "galaxy buds+", kSppStandard, 258, 266},
    {GBuds, "buds", "Galaxy Buds", "round", "galaxy buds (", kSppLegacy, 257, 257},
};

Model fromRow(const AppleRow &r)
{
    Can c = apple(r.level, r.headset, r.mic);
    if (r.pressOnly) c.swipe = false;
    return {Brand::Apple, r.key, r.name, "AirPods", r.shape, c, 0, {}};
}
Model fromRow(const GalaxyRow &r) { return {Brand::Samsung, r.key, r.name, "Galaxy Buds", r.shape, galaxyCan(r.model, 0), r.model, r.service}; }

std::string lower(std::string_view s)
{
    std::string o(s);
    std::transform(o.begin(), o.end(), o.begin(), [](unsigned char c) { return char(std::tolower(c)); });
    return o;
}

int hex4(std::string_view s)
{
    if (s.size() < 4) return -1;
    int v = 0;
    for (char c : s.substr(0, 4)) {
        const int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
        if (d < 0) return -1;
        v = v * 16 + d;
    }
    return v;
}
}

std::optional<Model> airpods(uint16_t product)
{
    for (const AppleRow &r : kApple) if (r.product == product) return fromRow(r);
    return {};
}

std::optional<Model> airpodsByNumber(std::string_view number)
{
    for (const NumberRow &r : kNumbers) if (number == r.number) return airpods(r.product);
    return {};
}

std::optional<Model> galaxy(int model)
{
    for (const GalaxyRow &r : kGalaxy) if (r.model == model) return fromRow(r);
    return {};
}

std::optional<Model> recognise(std::string_view modalias, const std::vector<std::string> &services, std::string_view name)
{
    const std::string m = lower(modalias);
    if (m.starts_with("bluetooth:v004cp")) {
        const int p = hex4(std::string_view(m).substr(16));
        return p < 0 ? std::nullopt : airpods(uint16_t(p));   // (Beats and others under Apple's number: not these)
    }
    const std::string prefix = kGalaxyIdPrefix;
    bool known = false;
    for (const std::string &s : services) {
        const std::string u = lower(s);
        if (!u.starts_with(prefix)) continue;
        known = true;
        const int id = hex4(std::string_view(u).substr(prefix.size()));
        for (const GalaxyRow &r : kGalaxy) if (id >= r.idFrom && id <= r.idTo) return fromRow(r);
    }
    const std::string n = lower(name);
    // Only names that say Galaxy (or the model's own service): "Maya's Buds2" may be anyone's
    if (known || n.find("galaxy") != std::string::npos)
        for (const GalaxyRow &r : kGalaxy) if (n.find(r.match) != std::string::npos) return fromRow(r);
    return {};
}

std::optional<Model> anyOther(std::string_view icon, const std::vector<std::string> &services, std::string_view name)
{
    // Music into it (A2DP sink), or a headset's two halves (HFP, HSP)
    static const char *const kMusic = "0000110b-", *const kTalk[] = {"0000111e-", "00001108-", "00001131-"};
    bool music = false, talk = false;
    for (const std::string &s : services) {
        const std::string u = lower(s);
        music = music || u.starts_with(kMusic);
        for (const char *t : kTalk) talk = talk || u.starts_with(t);
    }
    const std::string n = lower(name);
    const auto says = [&n](std::initializer_list<const char *> words) {
        for (const char *w : words) if (n.find(w) != std::string::npos) return true;
        return false;
    };
    const bool buds = says({"bud", "pods", "earphone", "in-ear", "tws", "true wireless", "freeclip"});
    const bool cans = says({"headphone", "headset", "over-ear", "on-ear"});
    if (says({"speaker", "soundbar", "soundlink", "boombox"})) return {};
    const bool headset = icon == "audio-headset" || icon == "audio-headphones" || icon == "audio-earbuds";
    // Cheap ones often call themselves just "audio", as a speaker does: then their name has to say it
    if (!headset && !(icon == "audio-card" && (buds || cans))) return {};
    if (!services.empty() && !music && !talk) return {};
    Model m;
    m.brand = Brand::Other;
    m.key = "other";
    m.name = std::string(name);
    // A pair with a microphone that doesn't say more is drawn as headphones
    m.family = buds ? "earbuds" : "headphones";
    m.shape = buds ? "round" : "headset";
    m.can.headset = true;              // one battery for both, if it says at all
    m.can.headsetMic = talk || services.empty();
    return m;
}

Can galaxyCan(int m, int rev)
{
    // Before it has said its revision (0), what every firmware of the model has
    const auto since = [rev](int r) { return rev >= r; };
    Can c;
    c.ears = true;
    c.headsetMic = true;
    c.caseBattery = m >= GBudsPlus;
    c.hold = m != GBudsOn;
    c.ask = c.hold;
    c.holdVolume = true;
    c.equalizer = true;
    c.find = true;
    c.touchLock = m != GBuds4 && m != GBuds4Pro && m != GBudsOn;
    c.noise = m != GBudsOn;
    c.cancel = m >= GBudsLive && m != GBudsOn;
    c.open = m != GBudsLive && m != GBudsOn;
    c.adaptive = m == GBuds4 || m == GBuds4Pro;
    c.cycle = c.cancel && c.open;
    c.cyclePair = c.cycle && !c.adaptive;
    c.strength = m == GBudsPro || m == GBudsFe || m == GBudsCore || m == GBuds3Fe;
    c.conversation = m == GBudsPro || m == GBuds2Pro || m == GBuds3Pro || m == GBuds4Pro;
    c.personal = m == GBuds4 || m == GBuds4Pro;
    switch (m) {
    case GBuds: case GBuds4Pro: c.ambientMax = 4; break;
    case GBudsPro: c.ambientMax = 3; break;
    case GBudsPlus: case GBuds2: case GBuds3: case GBuds4: c.ambientMax = 2; break;
    default: c.ambientMax = 0;      // the newer Pro models take it only with their tuning page
    }
    c.seamless = m == GBuds ? since(3) : m == GBudsPlus ? since(11) : m == GBudsLive ? since(3) : true;
    return c;
}
}
