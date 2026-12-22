#pragma once
#include <cstdint>
#include <map>
#include <string>
#include <tuple>
#include <variant>
#include "json.h"

namespace customstatus
{
enum class Delivery { Hit, Splash, Area, NativeArea, Beam, Arc, Spray };
struct SprayResource
{
    uint64_t id;
    bool operator<(const SprayResource& other) const { return id < other.id; }
};
using Source = std::variant<uint32_t, std::string, SprayResource>;

struct Target
{
    Delivery delivery;
    Source source;
    uint32_t slot;

    bool operator<(const Target& other) const
    {
        return std::tie(delivery, source, slot) < std::tie(other.delivery, other.source, other.slot);
    }
};

enum class SlotChoice { Legacy, Inherit, Empty, Stock, Custom };

inline bool MixedSlots(Delivery delivery)
{
    return delivery != Delivery::Area;
}

struct Override
{
    std::string name;
    float strength;
    SlotChoice choice = SlotChoice::Legacy;
    uint32_t stock = 0;
};

using Overrides = std::map<Target, Override>;

Overrides ReadOverrides(const hfjson::Value& settings);
bool WriteOverrides(hfjson::Value& settings, const Overrides& values);
}
