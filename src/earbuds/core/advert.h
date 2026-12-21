#pragma once
// What AirPods broadcast while their case is open or they're about (Apple's
// company number 0x004c, type 7). The start is in the clear: the model, the
// lid, rough charge. The end is one AES block only their owner can open.
#include "models.h"

#include <optional>

namespace earbuds
{
struct Advert {
    uint16_t product = 0;
    bool pairing = false;          // ready to pair with anyone: nothing after the model is known
    bool leftFirst = false;
    bool inCase = false;           // the bud that sends this is in the case
    enum Lid { Unknown, Open, Closed } lid = Unknown;
    int lidCount = 0;              // goes up each time the lid opens
    enum Busy { Free, Idle, Music, Call, Other } busy = Free;    // connected to something, and what for
    Charge box;                    // in tens
    std::array<uint8_t, 16> sealed{};
};
std::optional<Advert> readAdvert(View appleData);

/** The exact charges inside an advert, with the pair's own key. */
struct Charges { Charge left, right, box, one; };
std::optional<Charges> openAdvert(const Advert &a, View key, bool headset);

/** Did the pair with this identity key make this (changing) address? address: "AA:BB:CC:DD:EE:FF". */
bool isFrom(std::string_view address, View identityKey);
}
