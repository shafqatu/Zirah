#pragma once
// AirPods: their control channel (L2CAP PSM 0x1001), as written down by the
// LibrePods project (GPL-3.0) and superultrainc/pods (MIT). Written anew here.
#include "models.h"

namespace earbuds
{
class AppleTalk : public Talk
{
  public:
    static constexpr int kPsm = 0x1001;
    explicit AppleTalk(const Model &model);

    void start() override;
    void feed(View packet) override;
    bool set(std::string_view key, int value) override;
    bool rename(std::string_view name) override;
    void mic(bool on) override;
    void woken(int what) override;

    /** A packet as the service's log may show it (ZIRAH_EARBUDS_DEBUG): settings and reports
     *  in full, anything that may name a device, a person or a key only by its number and size */
    static std::string shown(View packet);

    // ---- Other devices they're connected to (read only: this computer never joins Apple's own switching) ----
    struct Other { std::string address; bool up = false; };
    /** Everything that's connected to them, or was lately (this computer too) */
    const std::vector<Other> &others() const { return m_others; }
    /** A press held while holding means Noise control, when presses come to us raw: the next mode */
    Noise nextNoise() const;

    /** The keys its own adverts are known by and read with; empty until it gave them */
    const Bytes &identityKey() const { return m_irk; }
    const Bytes &advertKey() const { return m_enc; }

  private:
    enum Step { Hello, Features, Done };
    enum Wake { TellMe = 1, NoiseSure = 2 };
    void control(uint8_t id, uint8_t a, uint8_t b = 0);
    void onBattery(View b);
    void onEars(View b);
    void onControl(View b);
    void onInfo(View b);
    void onKeys(View b);
    void onStem(View b);
    void onMic(View b);
    void onOthers(View b);
    void placeEars();
    void sendHolds();

    Step m_step = Hello;
    bool m_toldReady = false;
    // Which bud the packets call "the first": the battery's order says
    Side m_first = Side::Both;
    Place m_ear1 = Place::Away, m_ear2 = Place::Away;
    Bytes m_irk, m_enc;
    std::vector<Other> m_others;
    bool m_talking = false;
    bool m_passesPresses = false;       // it said it can hand held presses over (newer firmware)
    // The mode they said last, and whether one asked for since has had its answer
    Noise m_noiseHeard = Noise::Unknown;
    bool m_noiseAsked = false;
    int m_noiseWaits = 0;
    void limits();
};
}
