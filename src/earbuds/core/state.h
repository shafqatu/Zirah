#pragma once
// What Zirah knows about one pair of earbuds, and how it talks to them.
// Nothing in core/ uses Qt: it only turns bytes into this and back, so its
// tests run anywhere. Bytes come from a radio: every length is checked.
#include <array>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace earbuds
{
using Bytes = std::vector<uint8_t>;
using View = std::span<const uint8_t>;

enum class Brand { None, Apple, Samsung, Other };      // Other: any other make, or none
enum class Place { Away, Ear, Out, Case };      // Away: not connected, or it doesn't say
enum class Noise { Unknown = -1, Off = 0, Cancel = 1, Open = 2, Adaptive = 3 };
enum class Hold { Unknown = -1, Noise = 0, Ask = 1, Volume = 2, Other = 3 };
enum class Side { Both = 0, Left = 1, Right = 2 };

// The modes holding a bud goes through, as bits (ours; each brand's are translated)
constexpr int kCycleOff = 1, kCycleCancel = 2, kCycleOpen = 4, kCycleAdaptive = 8;

struct Charge {
    int level = -1;        // percent, -1 unknown
    bool charging = false;
    bool known() const { return level >= 0; }
    bool operator==(const Charge &) const = default;
};

/** What a model can do. Zirah shows only this much. */
struct Can {
    bool headset = false;          // one battery, worn over the ears
    bool caseBattery = false;
    bool ears = false;             // says whether it's in an ear
    bool noise = false;            // has listening modes: off and these
    bool cancel = false;           // noise cancellation
    bool open = false;             // Transparency / ambient sound
    bool adaptive = false;
    bool level = false;            // Adaptive: how much noise comes in, 0–100 (Apple)
    int ambientMax = 0;            // how loud the outside is, 0–max (Samsung); 0: no such setting
    bool strength = false;         // noise cancellation low or high (Samsung)
    bool conversation = false;
    bool personal = false;         // Personalized Volume / adaptive volume
    bool tone = false;             // the volume of its own sounds
    bool sleep = false;            // pauses when the wearer falls asleep
    bool hold = false;             // what holding a bud does, left and right
    bool ask = false;              // … can open Ask Zirah
    bool holdVolume = false;       // … can turn the volume (Samsung)
    bool cycle = false;            // which modes holding goes through
    bool cyclePair = false;        // … exactly two of them (Samsung before Buds4)
    bool speeds = false;           // time between presses, how long to hold
    bool swipe = false;
    bool touchLock = false;        // its touch areas can be switched off (Samsung)
    bool equalizer = false;        // sound presets kept in the earbuds (Samsung)
    bool micSide = false;
    bool headsetMic = false;       // a microphone, the ordinary way
    int stereoMic = 0;             // 0 no, 1 not proven on this model, 2 known to work
    bool rename = false;           // keeps its name itself
    bool switching = false;        // moves between this computer and an Apple device
    bool seamless = false;         // lets a Galaxy phone take it over (Samsung)
    bool find = false;             // can beep to be found
    bool operator==(const Can &) const = default;
};

/** Its settings as it reports them; -1: it hasn't said. */
struct Set {
    Noise noise = Noise::Unknown;
    int level = -1, ambient = -1, strength = -1;
    int conversation = -1, personal = -1, tone = -1, sleep = -1;
    Hold holdLeft = Hold::Unknown, holdRight = Hold::Unknown;
    int cycle = -1;
    int press = -1, holdTime = -1, swipe = -1, touch = -1;
    int equalizer = -1, micSide = -1, allowOff = -1, oneBud = -1, seamless = -1;
    bool operator==(const Set &) const = default;
};

struct State {
    Brand brand = Brand::None;
    std::string model;             // "AirPods Pro 2"
    std::string number;            // "A3047", "SM-R630"
    std::string name;              // the name it keeps itself
    std::string firmware;
    std::array<std::string, 3> serials;   // the case or pair, left, right: shown only when asked
    Can can;
    Set set;
    bool ready = false;            // it answered: what's above is from it
    Charge left, right, box, one;
    Place atLeft = Place::Away, atRight = Place::Away;
    /** How many are in an ear (a headset counts as two: both or none) */
    int worn() const { return int(atLeft == Place::Ear) + int(atRight == Place::Ear); }
    /** The lower of the two buds, the one that runs out first; -1 unknown */
    int lowest() const;
};

struct Event {
    enum Kind {
        Ready,             // answered; saved settings can go out
        HeldForAsk,        // held, where holding means Ask Zirah
        TalkStarted,       // Conversation Awareness: the wearer speaks (said again with each report while they do)
        TalkEnded,         // … stopped: the music comes back
        MicRunning,        // the stereo microphone's stream started / stopped
        MicStopped,
        Source,            // whose sound plays now: text is its address, value 0 nobody's, 1 a call, 2 sound
        OwnerElsewhere,    // they belong to another device now
        OwnerHere,
        GiveUp,            // another Apple device asks for them (text: its address)
        Devices,           // the devices connected to them changed (Talk::others)
        Keys               // it gave the keys its own adverts are known by
    } kind;
    Side side = Side::Both;
    std::string text;
    int value = 0;
};

/** The conversation with one pair: packets in, packets out. */
class Talk
{
  public:
    virtual ~Talk() = default;
    /** The channel is open: say hello. */
    virtual void start() = 0;
    /** What came in: one packet (Apple) or any piece of the stream (Samsung). */
    virtual void feed(View bytes) = 0;
    /** A setting by its name in Set ("noise", "level", "holdLeft" …); false: not for this model, or no such value. */
    virtual bool set(std::string_view key, int value) = 0;
    virtual bool rename(std::string_view) { return false; }
    /** A sound in the buds, to find them (never while worn). */
    virtual bool beep(bool) { return false; }
    virtual void mic(bool) {}
    /** The time it asked for with later() has passed (what: its own number for why) */
    virtual void woken(int) {}

    const State &state() const { return m_state; }

    std::function<void(Bytes)> send;
    std::function<void()> changed;
    std::function<void(const Event &)> event;
    std::function<void(View)> audio;       // one piece of the microphone's AAC-ELD stream
    /** Wake it (woken(what)) after this many milliseconds: core/ has no clock of its own */
    std::function<void(int ms, int what)> wake;

  protected:
    void out(Bytes b) { if (send) send(std::move(b)); }
    void tell() { if (changed) changed(); }
    void say(Event::Kind k, Side s = Side::Both, std::string text = {}, int v = 0) { if (event) event(Event{k, s, std::move(text), v}); }
    void later(int ms, int what) { if (wake) wake(ms, what); }
    State m_state;
};

inline int State::lowest() const
{
    if (one.known()) return one.level;
    if (left.known() && right.known()) {
        // One in the case isn't the one that runs out on you
        if (atLeft == Place::Case && atRight != Place::Case) return right.level;
        if (atRight == Place::Case && atLeft != Place::Case) return left.level;
        return left.level < right.level ? left.level : right.level;
    }
    return left.known() ? left.level : right.level;
}
}
