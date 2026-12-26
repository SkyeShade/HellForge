#pragma once
#include <cstdint>
#include <cstring>
#include <string_view>

namespace operationstatus
{
// Build 25480438. The number on a win card uses the four-argument integer setter,
// not SetElementNumber (a different text variable type). No edits to shared badge prices.
constexpr uintptr_t InitializePanel = 0x18C69C0, CountSetter = 0x143C9D0;
using SetCount = void (*)(void*, uint32_t, uint32_t, uint32_t);
using Read = int (*)(uintptr_t, void*, size_t);

inline bool Matches(uintptr_t game, int (*matches)(uintptr_t, const char*))
{
    return matches(game + InitializePanel, "4C 8B DC 53 57 48 81 EC A8 01 00 00 48 8B 05 3D 56 D7 00") &&
        matches(game + 0x1463213, "4D 8D 86 90 0A 03 00 48 8D 55 60 49 8D 8E 70 6F 0C 00 E8 96 37 46 00") &&
        matches(game + 0x1461DAE, "48 8D 8E 80 07 03 00") &&
        matches(game + 0x18C6EFB, "4C 8D AF 90 6A 00 00 8B E8") &&
        matches(game + 0x18C6FCA, "39 84 3E 40 4A 00 00") &&
        matches(game + 0x18C70CE, "41 8B 55 00 48 8D 8F 00 3C 00 00 48 69 C2 48 0E 00 00") &&
        matches(game + 0x1987014, "48 8D B1 C8 08 00 00") &&
        matches(game + 0x19875FD, "44 8B 43 0C 45 33 C9 BA 35 7B 2A AB 48 8B CE E8 BF 53 AB FF") &&
        matches(game + CountSetter, "40 53 48 83 EC 20 48 8B D9 48 81 C1 10 01 00 00 E8 1B D9 FF FF");
}

struct Award { uint32_t badge, medals; };
struct Receipt { char version[4], mission[36]; Award slots[3]; };
static_assert(sizeof(Receipt) == 64);

// 0x1371F40 copies the mission ID to the start of the result. 0x1461DAE copies that
// result to presenter +0x30780. The status panel belongs to the same presenter at +0xC6F70.
inline unsigned Apply(uintptr_t panel, std::string_view payload, Read read, SetCount set)
{
    if (panel < 0xC6F70 || payload.size() != sizeof(Receipt) || payload.substr(0, 4) != "HFM1") return 0;
    Receipt receipt;
    std::memcpy(&receipt, payload.data(), sizeof receipt);
    char mission[37];
    uint32_t rows = 0;
    if (read(panel - 0xC6F70 + 0x30780, mission, sizeof mission) || mission[36] || !mission[0] ||
        std::memcmp(mission, receipt.mission, 36) || read(panel + 0x6A90, &rows, sizeof rows) || rows > 3) return 0;
    unsigned updated = 0;
    for (unsigned i = 0; i < rows; ++i)
    {
        const auto card = panel + 0x3C00 + i * 0xE48;
        const auto award = receipt.slots[i];
        uint32_t badge;
        if (!award.badge || read(card + 0xE40, &badge, sizeof badge) || badge != award.badge) continue;
        set(reinterpret_cast<void*>(card + 0x8C8), 0xAB2A7B35, award.medals, 0);
        ++updated;
    }
    return updated;
}
}
