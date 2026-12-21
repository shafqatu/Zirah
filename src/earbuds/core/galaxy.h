#pragma once
// Galaxy Buds: their messages over a serial Bluetooth channel, as written
// down by the GalaxyBudsClient project (GPL-3.0). Written anew here.
#include "models.h"

namespace earbuds
{
/** The checksum at a message's end (CRC-16/XMODEM over its number and content). */
uint16_t galaxyCheck(View b);

class GalaxyTalk : public Talk
{
  public:
    // The message numbers Zirah uses
    enum Id : uint8_t {
        GetAll = 38, SerialNumbers = 41, Ack = 66, Status = 96, ExtendedStatus = 97, OneBudNoise = 111, NoiseUpdate = 119, SetNoise = 120,
        HoldCycle = 121, SetConversation = 122, SetAmbient = 128, AmbientUpdate = 129, SetStrength = 131, AmbientVolume = 132, SetEqualizer = 134,
        ManagerInfo = 136, TouchLock = 144, TouchUpdate = 145, TouchOption = 146, HeldOther = 147, SetReduction = 152, ReductionUpdate = 155,
        FindStart = 160, FindStop = 161, Seamless = 175, AdaptiveVolume = 217
    };
    explicit GalaxyTalk(const Model &model);

    void start() override;
    void feed(View bytes) override;
    bool set(std::string_view key, int value) override;
    bool beep(bool on) override;
    /** Their serial numbers come a moment later (changed()) */
    void askSerials() { request(SerialNumbers); }

    /** A message as it goes over the air (also what the tests' pretend Buds use). */
    static Bytes frame(int model, uint8_t id, View content, bool answer = false);

  private:
    void message(uint8_t id, View content);
    void onStatus(View b);
    void onExtended(View b);
    void onAll(View b);
    void places(uint8_t b);
    void charging(uint8_t b);
    void request(uint8_t id, Bytes content = {}) { out(frame(m_model, id, content)); }
    void sendTouch();
    Hold holdFrom(uint8_t code) const;
    uint8_t holdCode(Hold h, bool left) const;

    int m_model;
    int m_revision = 0;
    bool m_toldReady = false;
    Bytes m_in;
    uint8_t m_touch = 0;          // the touch areas' bits as they were, kept when the lock changes
    uint8_t m_optionLeft = 2, m_optionRight = 2;
};
}
