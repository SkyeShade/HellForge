#pragma once

#include "hellforge_mod.h"
#include <atomic>
#include <cmath>
#include <cstdint>
#include <functional>
#include <optional>

namespace missiontimer
{
// Build 25480438, the timer widget's mission-kind mapping (0x17BA940 and 0xACF5E0).
inline constexpr uint64_t Directors[][7] = {
    {0xD47AFFEE94BD098FULL, 0x0E5F20CAB6E2EA5DULL, 0x2EE781A5B42E9904ULL, 0x84B4FD5378D79D27ULL,
     0x44FD712DDCA794B9ULL, 0xD337A7BFDA8F4B10ULL, 0xE2262DC92FA7A896ULL},
    {0x9BA2E41C218B41FFULL, 0x014814C021721D41ULL, 0xE074A822F551274FULL, 0, 0x33296F9C47993942ULL, 0, 0x0CE050AB214FEC85ULL},
    {0x392C6D2A6B9934FFULL, 0x7D6CFDB4F41AD1C1ULL, 0x252C22DE9FBE9801ULL, 0, 0xB451E82DEA028938ULL, 0, 0x74DF12368C8F2B4AULL}
};

inline uint64_t Director(uint32_t faction, uint8_t kind)
{
    if (faction < 2 || faction > 4) return 0;
    const unsigned column = kind == 2 ? 1 : kind >= 4 && kind <= 8 ? kind - 2 : 0;
    return Directors[faction - 2][column];
}

// HiveMind is absent from the loader component profile. Resolve it by name on the game
// thread and publish seconds only. Never retain a pointer into a previous entity load.
class DirectorTimes
{
    std::atomic<float> seconds[3][7]{};
    std::atomic<unsigned> requests{0};
public:
    void Warm() { requests.store((1u << 21) - 1); }

    float Get(uint64_t id)
    {
        if (!id) return 0;
        for (unsigned i = 0; i < 21; ++i)
            if (Directors[i / 7][i % 7] == id)
            {
                requests.fetch_or(1u << i);
                return seconds[i / 7][i % 7].load();
            }
        return 0;
    }

    void Update(HfMod* mod)
    {
        if (!requests.load()) return;
        const unsigned mask = requests.exchange(0);
        const auto* api = HF_API(mod);
        const auto lookup = hf_fn_HiveMindDefinition(mod);
        for (unsigned i = 0; i < 21; ++i)
        {
            const auto id = Directors[i / 7][i % 7];
            if (!id || !(mask & (1u << i))) continue;
            const auto* record = lookup ? lookup(id) : nullptr;
            float value = 0;
            if (!record || api->read(uintptr_t(record) + offsetof(HfHiveMind, mission_duration), &value, sizeof value))
                value = 0;
            seconds[i / 7][i % 7].store(value);
        }
    }
};

using Read = std::function<bool(uintptr_t, void*, size_t)>;

// Same bounded table as difficulty_countdown.c. Only the mission's own delta belongs in the editable base.
struct DeltaTable
{
    uint64_t a[10]{};
    bool Load(uintptr_t game, const Read& read)
    {
        uintptr_t holder, table;
        if (!game || !read(game + 0x346BF98, &holder, 8) || !holder ||
            !read(holder + 0xF12E98, &table, 8) || !table || !read(table, a, sizeof a)) return false;
        for (unsigned i = 0; i < 10; i += 2)
            if (!a[i] || a[i + 1] > (i == 8 ? 0x1000000 : 0x100000)) return false;
        return a[1] != 0;
    }

    bool Find(uint64_t key, uint32_t (&delta)[2], const Read& read) const
    {
        uint64_t slot = key % a[1];
        for (uint64_t n = 0; n < a[1] && n < 4096; ++n, slot = (slot + 1) % a[1])
        {
            uint64_t pair[2];
            if (!read(a[0] + slot * 16, pair, sizeof pair) || !pair[0]) return false;
            if (pair[0] != key) continue;
            uint32_t index = uint32_t(pair[1]);
            return index < a[3] && read(a[2] + index * 8, delta, sizeof delta) &&
                delta[1] <= a[5] && delta[0] <= a[5] - delta[1];
        }
        return false;
    }

    bool Apply(uint32_t first, uint32_t count, float& seconds, const Read& read) const
    {
        if (first > a[7] || count > a[7] - first) return false;
        for (uint32_t i = first; i < first + count; ++i)
        {
            uint32_t member[3];
            if (!read(a[6] + i * 12, member, sizeof member)) return false;
            if (member[0] >= 120 || uint64_t(member[0]) + member[1] <= 116) continue;
            if (member[0] != 116 || member[1] != 4 || member[2] + 4ULL > a[9]) return false;
            if (!read(a[8] + member[2], &seconds, sizeof seconds)) return false;
        }
        return true;
    }
};

inline bool MissionDuration(uintptr_t game, uint64_t key, float& seconds, const Read& read)
{
    if (!key) return true;
    DeltaTable table;
    uint32_t delta[2];
    if (!table.Load(game, read) || !table.Find(key, delta, read)) return false;
    for (uint32_t i = 0; i < delta[0]; ++i)
    {
        uint32_t component[3];
        if (!read(table.a[4] + (delta[1] + i) * 12, component, sizeof component)) return false;
        if (component[0] == 212) return table.Apply(component[1], component[2], seconds, read);
    }
    return true;
}
}
