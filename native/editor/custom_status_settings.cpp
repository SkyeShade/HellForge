#include "custom_status_settings.h"
#include "custom_status_choices.h"
#include <algorithm>
#include <cmath>
#include <charconv>
#include <limits>
#include <optional>
#include <set>

namespace customstatus
{
namespace
{
constexpr const char* Key = "custom_status_overrides";
constexpr size_t MaxSettingsBytes = 64u << 10;

bool Qualified(const std::string& name) { return QualifiedSeparator(name) != std::string::npos; }

std::optional<Delivery> ReadDelivery(const std::string& name)
{
    if (name == "hit") return Delivery::Hit;
    if (name == "splash") return Delivery::Splash;
    if (name == "area") return Delivery::Area;
    if (name == "native-area") return Delivery::NativeArea;
    if (name == "beam") return Delivery::Beam;
    if (name == "arc") return Delivery::Arc;
    if (name == "spray") return Delivery::Spray;
    return {};
}

const char* WriteDelivery(Delivery value)
{
    switch (value)
    {
    case Delivery::Hit: return "hit";
    case Delivery::Splash: return "splash";
    case Delivery::Area: return "area";
    case Delivery::NativeArea: return "native-area";
    case Delivery::Beam: return "beam";
    case Delivery::Arc: return "arc";
    case Delivery::Spray: return "spray";
    }
    return nullptr;
}

bool Duplicated(const hfjson::Value& object, const char* key)
{
    return std::count_if(object.members.begin(), object.members.end(),
        [key](const auto& member) { return member.first == key; }) > 1;
}

std::optional<uint32_t> ReadU32(const hfjson::Value& object, const char* key)
{
    const auto* value = object.Find(key, hfjson::Value::Number);
    if (!value) return {};
    double number = value->AsNumber(-1);
    if (!std::isfinite(number) || number < 0 || number > std::numeric_limits<uint32_t>::max() || std::floor(number) != number) return {};
    return static_cast<uint32_t>(number);
}

std::optional<Source> ReadStockSource(const hfjson::Value& row, Delivery delivery)
{
    if (delivery != Delivery::Spray)
    {
        const auto id = ReadU32(row, "stock_source");
        return id && *id ? std::optional<Source>(*id) : std::nullopt;
    }
    const auto hex = row.GetString("stock_source");
    /* JSON numbers cannot preserve all bits of a resource identifier. */
    if (hex.size() != 18 || hex.compare(0, 2, "0x")) return {};
    uint64_t id = 0;
    const auto end = hex.data() + hex.size();
    const auto result = std::from_chars(hex.data() + 2, end, id, 16);
    return result.ec == std::errc{} && result.ptr == end && id ? std::optional<Source>(SprayResource{id}) : std::nullopt;
}

std::optional<Target> ReadTarget(const hfjson::Value& row)
{
    const auto delivery = ReadDelivery(row.GetString("delivery"));
    const auto slot = ReadU32(row, "slot");
    if (!delivery || !slot || *slot > 3) return {};
    if (!row.Find("mod_source"))
    {
        if (auto stock = ReadStockSource(row, *delivery)) return Target{*delivery, std::move(*stock), *slot};
    }
    else if (!row.Find("stock_source"))
    {
        auto mod = row.GetString("mod_source");
        if (Qualified(mod)) return Target{*delivery, std::move(mod), *slot};
    }
    return {};
}

constexpr const char* ChoiceName(SlotChoice choice)
{
    switch (choice)
    {
    case SlotChoice::Inherit: return "inherit";
    case SlotChoice::Empty: return "empty";
    case SlotChoice::Stock: return "stock";
    case SlotChoice::Custom: return "custom";
    default: return nullptr;
    }
}

bool ValidStrength(float value) { return std::isfinite(value) && value > 0 && value <= 1000; }

bool Valid(const Override& value)
{
    if (value.choice == SlotChoice::Stock) return value.name.empty() && value.stock && std::isfinite(value.strength);
    if (value.stock) return false;
    if (value.choice == SlotChoice::Custom || (value.choice == SlotChoice::Legacy && !value.name.empty()))
        return Qualified(value.name) && ValidStrength(value.strength);
    return value.name.empty() && value.strength == 0;
}

std::optional<Override> ReadLegacy(const hfjson::Value& row, float strength)
{
    const auto* name = row.Find("name", hfjson::Value::String);
    if (!name || row.Find("stock_status")) return {};
    return Override{name->text, strength};
}

std::optional<Override> ReadTagged(const hfjson::Value& row, float strength)
{
    for (auto choice : {SlotChoice::Inherit, SlotChoice::Empty, SlotChoice::Stock, SlotChoice::Custom})
    {
        if (row.GetString("mode") != ChoiceName(choice)) continue;
        if ((choice == SlotChoice::Custom) != (row.Find("name") != nullptr) ||
            (choice == SlotChoice::Stock) != (row.Find("stock_status") != nullptr)) return {};
        return Override{row.GetString("name"), strength, choice, ReadU32(row, "stock_status").value_or(0)};
    }
    return {};
}

std::optional<Override> ReadOverride(const hfjson::Value& row, Delivery delivery)
{
    const auto* strength = row.Find("strength", hfjson::Value::Number);
    if (!strength) return {};
    const double value = strength->AsNumber(-1);
    if (!std::isfinite(value) || std::abs(value) > 3.4e38) return {};
    const bool tagged = row.Find("mode") != nullptr;
    if (tagged && !MixedSlots(delivery)) return {};
    auto result = tagged ? ReadTagged(row, static_cast<float>(value)) : ReadLegacy(row, static_cast<float>(value));
    return result && Valid(*result) ? result : std::nullopt;
}

bool WriteTargetSource(hfjson::Value& row, const Target& target)
{
    using V = hfjson::Value;
    if (const auto* id = std::get_if<uint32_t>(&target.source))
    {
        if (!*id || target.delivery == Delivery::Spray) return false;
        row.At("stock_source") = V::MakeNumber(*id, true);
    }
    else if (const auto* resource = std::get_if<SprayResource>(&target.source))
    {
        if (!resource->id || target.delivery != Delivery::Spray) return false;
        const auto digits = "0123456789abcdef";
        std::string hex = "0x0000000000000000";
        uint64_t id = resource->id;
        for (size_t i = hex.size(); i > 2; id >>= 4) hex[--i] = digits[id & 15];
        row.At("stock_source") = V::MakeString(hex);
    }
    else
    {
        const auto& qualified = std::get<std::string>(target.source);
        if (!Qualified(qualified)) return false;
        row.At("mod_source") = V::MakeString(qualified);
    }
    return true;
}

std::optional<hfjson::Value> WriteRow(const Target& target, const Override& value)
{
    using V = hfjson::Value;
    const char* delivery = WriteDelivery(target.delivery);
    if (!delivery || target.slot > 3 || !Valid(value) ||
        (value.choice != SlotChoice::Legacy && !MixedSlots(target.delivery))) return {};
    V row;
    row.kind = V::Object;
    row.At("delivery") = V::MakeString(delivery);
    if (!WriteTargetSource(row, target)) return {};
    row.At("slot") = V::MakeNumber(target.slot, true);
    if (const char* mode = ChoiceName(value.choice)) row.At("mode") = V::MakeString(mode);
    if (value.choice == SlotChoice::Legacy || value.choice == SlotChoice::Custom)
        row.At("name") = V::MakeString(value.name);
    if (value.choice == SlotChoice::Stock) row.At("stock_status") = V::MakeNumber(value.stock, true);
    row.At("strength") = V::MakeNumber(value.strength, false);
    return row;
}
}

Overrides ReadOverrides(const hfjson::Value& settings)
{
    Overrides values;
    const auto* section = settings.Find(Key, hfjson::Value::Array);
    if (!section || Duplicated(settings, Key)) return values;
    std::set<Target> seen;
    for (const auto& row : section->items)
    {
        if (row.kind != hfjson::Value::Object || Duplicated(row, "delivery") || Duplicated(row, "slot") ||
            Duplicated(row, "stock_source") || Duplicated(row, "mod_source")) continue;
        auto target = ReadTarget(row);
        if (!target) continue;
        if (!seen.insert(*target).second) { values.erase(*target); continue; }
        if (Duplicated(row, "name") || Duplicated(row, "strength") ||
            Duplicated(row, "mode") || Duplicated(row, "stock_status")) continue;
        if (auto value = ReadOverride(row, target->delivery)) values.emplace(std::move(*target), std::move(*value));
    }
    return values;
}

bool WriteOverrides(hfjson::Value& settings, const Overrides& values)
{
    if (settings.kind != hfjson::Value::Object || Duplicated(settings, Key)) return false;
    auto candidate = settings;
    candidate.Erase(Key);
    if (!values.empty())
    {
        auto& rows = candidate.At(Key);
        rows.kind = hfjson::Value::Array;
        for (const auto& [target, value] : values)
        {
            auto row = WriteRow(target, value);
            if (!row) return false;
            rows.items.push_back(std::move(*row));
        }
    }
    if (hfjson::Write(candidate).size() > MaxSettingsBytes) return false;
    settings = std::move(candidate);
    return true;
}
}
