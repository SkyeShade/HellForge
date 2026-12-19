#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>
#include "../custom_status_clock.h"

#ifndef HFC_PINNED_SAMPLE
int main(void) { fputs("RED: no verified current-game and simulation clock snapshot\n", stderr); return 7; }
#else
static const HfcSource source = {0x100, 0x200, 0x0C, 0x18, 4};
static uintptr_t game = 0x300, clock = 0x400;
static uint32_t state = 4;
static uint64_t us = 100;
static int clockReads, movesClock, failsClock, transitions;

static int Reader(uintptr_t at, void* out, size_t size)
{
    const void* value = NULL;
    if (at == source.gameSlot && size == sizeof game) value = &game;
    if (at == source.clockSlot && size == sizeof clock)
    {
        clockReads++;
        if (movesClock && clockReads == 2) clock += 0x100;
        value = &clock;
    }
    if (at == game + source.stateAt && size == sizeof state) value = &state;
    if (at == clock + source.timeAt && size == sizeof us)
    {
        if (failsClock) return 0;
        if (transitions) state = 3;
        value = &us;
    }
    if (!value) return 0;
    memcpy(out, value, size);
    return 1;
}

int main(void)
{
    HfcSample sample = {0};
    assert(HfcReadPinned(&source, Reader, &sample) == HFC_ACTIVE);
    assert(sample.game == game && sample.clock == clock && sample.rawUs == us && sample.live == 1);
    transitions = 1;
    assert(HfcReadPinned(&source, Reader, &sample) == HFC_UNKNOWN && !sample.live);
    transitions = 0; clockReads = 0;
    assert(HfcReadPinned(&source, Reader, &sample) == HFC_INACTIVE && !sample.live && !clockReads);
    state = 4; failsClock = 1;
    assert(HfcReadPinned(&source, Reader, &sample) == HFC_UNKNOWN && !sample.live);
    failsClock = 0; movesClock = 1; clockReads = 0;
    assert(HfcReadPinned(&source, Reader, &sample) == HFC_UNKNOWN && !sample.live);
    movesClock = 0; game = UINTPTR_MAX;
    assert(HfcReadPinned(&source, Reader, &sample) == HFC_UNKNOWN && !sample.live);
    puts("PASS same game/clock snapshot required; missing, replaced or transitioning state never qualifies");
}
#endif
