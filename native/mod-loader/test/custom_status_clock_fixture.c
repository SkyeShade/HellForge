#include <assert.h>
#include <stdint.h>
#include <stdio.h>

#if __has_include("../custom_status_clock.h")
#include "../custom_status_clock.h"

static void Expect(HfcEpoch* epoch, HfcSample sample, uint64_t expected, uint64_t us)
{
    HfcTime out = {UINT64_MAX, UINT64_MAX};
    assert(HfcObserve(epoch, &sample, &out) == (expected != 0));
    assert(out.world == expected && out.microseconds == us);
}

int main(void)
{
    HfcEpoch epoch = {0};
    HfcSample live = {.game = 1, .clock = 2, .rawUs = 900, .live = 1};
    Expect(&epoch, live, 1, 0);
    Expect(&epoch, live, 1, 0); /* stopped simulation time cannot tick effects */
    live.rawUs = 1900;
    Expect(&epoch, live, 1, 1000);
    Expect(&epoch, (HfcSample){0}, 0, 0);
    Expect(&epoch, live, 2, 0); /* same pointers and forward clock do not survive an observed transition */
    live.rawUs -= 1;
    Expect(&epoch, live, 3, 0); /* clock rewind */
    live.rawUs += 99;
    Expect(&epoch, live, 3, 99);
    live.clock++;
    Expect(&epoch, live, 4, 0); /* game changed its clock object during a mission */
    live.game++;
    Expect(&epoch, live, 5, 0);
    live.live = -1;
    Expect(&epoch, live, 0, 0);
    live.live = 1;
    live.rawUs = UINT64_MAX - 5;
    Expect(&epoch, live, 6, 0);
    live.rawUs += 5;
    Expect(&epoch, live, 6, 5); /* elapsed microseconds stay exact near raw clock exhaustion */
    epoch.sequence = UINT64_MAX;
    live.rawUs = 0;
    Expect(&epoch, live, 0, 0); /* a generation may not alias another */
    Expect(&epoch, live, 0, 0);
    puts("PASS status time follows mission generation, pause, replacement, rewind and unreadable samples");
}
#else
int main(void)
{
    fputs("RED: status adapters have no common game-clock/mission-generation contract\n", stderr);
    return 7;
}
#endif
