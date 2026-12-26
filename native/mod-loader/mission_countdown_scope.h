#pragma once
#include <stdint.h>
#include <string.h>

enum { HF_MISSION_ROWS = 162, HF_MISSION_SCOPE_BYTES = 0x344, HF_MISSION_COUNTDOWN_SCOPES = HF_MISSION_ROWS * 10,
    HF_MISSION_DELTA_LIMIT = 10 };

typedef struct HfMissionRawScope {
    uint32_t id, enabled, faction, low, high, title;
} HfMissionRawScope;

typedef struct HfMissionCountdownValue {
    uint32_t faction, title, difficulty;
    float seconds;
} HfMissionCountdownValue;

typedef struct HfMissionCountdown {
    HfMissionCountdownValue value;
    uint64_t delta;
} HfMissionCountdown;

static inline HfMissionRawScope HfMissionReadScope(const uint8_t* bytes)
{
    HfMissionRawScope row = {0, 0, 0, 0, 0, 0};
    memcpy(&row.id, bytes, 4);
    row.enabled = bytes[4];
    memcpy(&row.faction, bytes + 8, 4);
    memcpy(&row.low, bytes + 0xC, 4);
    memcpy(&row.high, bytes + 0x10, 4);
    memcpy(&row.title, bytes + 0x340, 4);
    return row;
}

static inline int HfMissionCountdownSeconds(float seconds)
{
    return seconds >= 60.0f && seconds <= 2500.0f;
}

static inline int HfInsertMissionTimer(uint64_t missionDelta, uint64_t hash, uint32_t* count, uint64_t* deltas)
{
    /* The launch adds the mission delta before its modifiers. Preserve the order of every original entry. */
    uint32_t at = 0;
    if (missionDelta)
    {
        while (at < *count && deltas[at] != missionDelta) ++at;
        if (at == *count) return 0;
        ++at;
    }
    for (uint32_t i = *count; i > at; --i) deltas[i] = deltas[i - 1];
    deltas[at] = hash;
    ++*count;
    return 1;
}

static inline int HfMissionCountdownAppend(const HfMissionRawScope* scope, uint32_t difficulty, uint64_t missionDelta,
    const HfMissionCountdown* values, uint32_t length, uint32_t* count, uint64_t* deltas)
{
    if (!scope->id || !scope->enabled || !scope->low || !scope->title || scope->faction < 2 || scope->faction > 4 ||
        difficulty < 1 || difficulty > 10 || difficulty < scope->low || difficulty > scope->high ||
        *count >= HF_MISSION_DELTA_LIMIT) return 0;
    uint64_t hash = 0;
    for (uint32_t i = 0; i < length; ++i)
    {
        const HfMissionCountdown* item = &values[i];
        if (item->value.faction != scope->faction || item->value.title != scope->title || item->value.difficulty != difficulty) continue;
        if (!item->delta || !HfMissionCountdownSeconds(item->value.seconds) || (hash && hash != item->delta)) return 0;
        hash = item->delta;
    }
    if (!hash) return 0;
    for (uint32_t i = 0; i < *count; ++i) if (deltas[i] == hash) return 0;
    return HfInsertMissionTimer(missionDelta, hash, count, deltas);
}
