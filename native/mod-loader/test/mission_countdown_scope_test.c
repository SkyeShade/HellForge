#undef NDEBUG
#include "../mission_countdown_scope.h"
#include <assert.h>
#include <stdio.h>

int main(void)
{
    uint8_t bytes[HF_MISSION_SCOPE_BYTES] = {0};
    uint32_t id = 0x6e079048, faction = 3, low = 3, high = 10, era = 390605646, air = 1255258576;
    memcpy(bytes, &id, 4); bytes[4] = 1; memcpy(bytes + 8, &faction, 4);
    memcpy(bytes + 0xC, &low, 4); memcpy(bytes + 0x10, &high, 4); memcpy(bytes + 0x340, &era, 4);
    HfMissionRawScope scope = HfMissionReadScope(bytes);
    const HfMissionCountdown values[] = {{{3, 390605646, 3, 765.5f}, 33}, {{3, 1255258576, 3, 200.0f}, 77}};
    uint64_t deltas[HF_MISSION_DELTA_LIMIT] = {7, 11};
    uint32_t count = 2;
    assert(HfMissionCountdownAppend(&scope, 3, values, 2, &count, deltas) &&
           count == 3 && deltas[0] == 7 && deltas[1] == 11 && deltas[2] == 33);
    assert(!HfMissionCountdownAppend(&scope, 3, values, 2, &count, deltas) && count == 3);
    /* Each real launch supplies a fresh list; no previous setting crosses into the next launch. */
    scope.title = air;
    count = 2;
    assert(HfMissionCountdownAppend(&scope, 3, values, 2, &count, deltas) && count == 3 && deltas[2] == 77);
    count = 2;
    assert(!HfMissionCountdownAppend(&scope, 4, values, 2, &count, deltas) && count == 2);
    scope.high = 11;
    assert(!HfMissionCountdownAppend(&scope, 11, values, 2, &count, deltas) && count == 2);
    scope.faction = 4;
    assert(!HfMissionCountdownAppend(&scope, 3, values, 2, &count, deltas) && count == 2);
    scope.faction = 3;
    count = HF_MISSION_DELTA_LIMIT;
    assert(!HfMissionCountdownAppend(&scope, 3, values, 2, &count, deltas) && count == HF_MISSION_DELTA_LIMIT);
    puts("Mission countdown: loaded scope, stock next launch, no duplicate, D11 untouched, bounded stock list.");
}
