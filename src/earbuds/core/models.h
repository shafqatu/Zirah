#pragma once
// Which earbuds these are, and what each model can do.
#include "state.h"

#include <optional>

namespace earbuds
{
struct Model {
    Brand brand = Brand::None;
    std::string key;         // "airpods-pro-2", "buds3-pro"
    std::string name;        // "AirPods Pro 2"
    std::string family;      // the word sentences use: "AirPods", "Galaxy Buds"; "earbuds" or "headphones" for any other make
    std::string shape;       // which of Zirah's own drawings: stem, bean, round, headset
    Can can;
    int samsung = 0;         // Galaxy Buds: the model's number in the protocol's own order
    std::string service;     // Galaxy Buds: the Bluetooth service its messages go over
};

/** From BlueZ: Device1's Modalias, its services (lower case) and its name. */
std::optional<Model> recognise(std::string_view modalias, const std::vector<std::string> &services, std::string_view name);
/**
 * Earbuds or headphones of any other make, or of none: what plain Bluetooth
 * tells. @icon: BlueZ's word for the kind of device ("audio-headset",
 * "audio-headphones", "audio-card" for anything else that plays). Speakers aren't.
 */
std::optional<Model> anyOther(std::string_view icon, const std::vector<std::string> &services, std::string_view name);
/** An AirPods product number, as in its Modalias and its adverts. */
std::optional<Model> airpods(uint16_t product);
/** From the number printed on them ("A3047"), which the AirPods say themselves. */
std::optional<Model> airpodsByNumber(std::string_view number);

// Galaxy Buds models in the protocol's order (GalaxyBudsClient's Models): later ones add fields
enum GalaxyModel { GBuds = 1, GBudsPlus, GBudsLive, GBudsPro, GBuds2, GBuds2Pro, GBudsFe, GBudsCore, GBuds3, GBuds3Pro, GBuds3Fe, GBuds4, GBuds4Pro, GBudsOn };
std::optional<Model> galaxy(int model);
/** What this model with this revision of its messages can do (older firmware has fewer settings). */
Can galaxyCan(int model, int revision);
}
