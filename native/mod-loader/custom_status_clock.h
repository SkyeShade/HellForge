#pragma once

#include <stddef.h>
#include <stdint.h>

typedef struct HfcSample
{
    uintptr_t game, clock;
    uint64_t rawUs;
    int live;
} HfcSample;

typedef struct HfcEpoch
{
    uint64_t sequence, startUs;
    HfcSample active;
} HfcEpoch;

typedef struct HfcTime { uint64_t world, microseconds; } HfcTime;

/* Observe on the one game thread. A gap makes old lifetimes unprovable, even if the raw pointers later repeat. */
static inline int HfcObserve(HfcEpoch* epoch, const HfcSample* sample, HfcTime* out)
{
    *out = (HfcTime){0};
    if (sample->live != 1 || !sample->game || !sample->clock)
    {
        epoch->active = (HfcSample){0};
        return 0;
    }
    const HfcSample old = epoch->active;
    if (old.game != sample->game || old.clock != sample->clock || sample->rawUs < old.rawUs)
    {
        if (epoch->sequence == UINT64_MAX)
        {
            epoch->active = (HfcSample){0};
            return 0;
        }
        epoch->sequence++;
        epoch->startUs = sample->rawUs;
    }
    epoch->active = *sample;
    *out = (HfcTime){epoch->sequence, sample->rawUs - epoch->startUs};
    return 1;
}

#define HFC_PINNED_SAMPLE
typedef enum HfcState { HFC_UNKNOWN, HFC_INACTIVE, HFC_ACTIVE } HfcState;
typedef struct HfcSource
{
    uintptr_t gameSlot, clockSlot;
    uint32_t stateAt, timeAt, mission;
} HfcSource;

typedef int (*HfcReader)(uintptr_t address, void* out, size_t size);

static inline int HfcReadState(const HfcSource* source, HfcReader read, uintptr_t game, uint32_t* state)
{
    return game && game <= UINTPTR_MAX - source->stateAt && read(game + source->stateAt, state, sizeof *state) == 1;
}

static inline int HfcSameGame(const HfcSource* source, HfcReader read, uintptr_t game, uint32_t state)
{
    uintptr_t current = 0;
    uint32_t stateNow = 0;
    return read(source->gameSlot, &current, sizeof current) == 1 && current == game &&
        HfcReadState(source, read, current, &stateNow) && stateNow == state;
}

static inline int HfcReadTime(const HfcSource* source, HfcReader read, uintptr_t* clock, uint64_t* us)
{
    uintptr_t current = 0;
    return read(source->clockSlot, clock, sizeof *clock) == 1 && *clock && *clock <= UINTPTR_MAX - source->timeAt &&
        read(*clock + source->timeAt, us, sizeof *us) == 1 &&
        read(source->clockSlot, &current, sizeof current) == 1 && current == *clock;
}

/* Match the root and clock around the read. An unreadable or transitioning sample does not attest a mission. */
static inline HfcState HfcReadPinned(const HfcSource* source, HfcReader read, HfcSample* out)
{
    *out = (HfcSample){0};
    uintptr_t game = 0, clock = 0;
    uint32_t state = 0;
    uint64_t rawUs = 0;
    if (!source || !read || read(source->gameSlot, &game, sizeof game) != 1 ||
        !HfcReadState(source, read, game, &state)) return HFC_UNKNOWN;
    if (state != source->mission) return HfcSameGame(source, read, game, state) ? HFC_INACTIVE : HFC_UNKNOWN;
    if (!HfcReadTime(source, read, &clock, &rawUs) || !HfcSameGame(source, read, game, state)) return HFC_UNKNOWN;
    *out = (HfcSample){game, clock, rawUs, 1};
    return HFC_ACTIVE;
}
