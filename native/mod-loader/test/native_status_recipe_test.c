// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include <math.h>
#include <stdint.h>
#include <string.h>

#include "../native_status_recipe.h"

static int Known(uint32_t id) { return id == 12 || id == 127; }

int main(void)
{
    HfNativeStatusField a = {.size=sizeof a,.radius=40.0f,.seconds=11.5f};
    HfNativeStatusField b = {.size=sizeof b,.radius=24.0f,.seconds=5.0f,.stock={{12,2},{127,1}}};
    HfnrTemplate first = {0}, second = {0};
    assert(HfnrCompile(&a,Known,&first) && HfnrCompile(&b,Known,&second));
    assert(first.radius == 40.0f && first.seconds == 11.5f && !first.spec.slots[0].id);
    assert(second.radius == 24.0f && second.spec.slots[1].id == 127 && second.spec.slots[1].strength == 1);
    b.stock[0] = (HfNativeStatusSlot){0};
    assert(!HfnrCompile(&b,Known,&first) && first.radius == 40.0f);
    b.stock[0] = (HfNativeStatusSlot){128,1};
    assert(!HfnrCompile(&b,Known,&first));
    a.stock[0].strength = 5;
    assert(!HfnrCompile(&a,Known,&first));
    a.stock[0].strength = 0;
    a.radius = INFINITY;
    assert(!HfnrCompile(&a,Known,&first));
    a.radius = 40.0f; a.seconds = NAN;
    assert(!HfnrCompile(&a,Known,&first));
    a.seconds = 11.5f;
    const uint32_t legacy = offsetof(HfNativeStatusField,reserved);
    a.size = legacy;
    assert(HfnrCompile(&a,Known,&first));
    for (a.size = legacy + 1; a.size < sizeof a; ++a.size) assert(!HfnrCompile(&a,Known,&first));
    a.size = legacy - 1;
    assert(!HfnrCompile(&a,Known,&first));
    a.size = sizeof a;
    a.reserved[0] = 650;
    assert(!HfnrCompile(&a,Known,&first));
    a.reserved[0] = 0;
    a.reserved[1] = 1;
    assert(!HfnrCompile(&a,Known,&first));
    a.reserved[1] = 0;
    assert(HfnrCompile(&a,Known,&first));
    return 0;
}
