#include <assert.h>
#include <stdint.h>
#include <string.h>
#include "../copied_projectile_damage.h"

int main(void)
{
    CopyDamage copy = {0}, sibling = {0};
    uint32_t donor[19], other[19], before[19];
    for (uint32_t i = 0; i < 19; ++i) { donor[i] = 100 + i; other[i] = 200 + i; }
    memcpy(before, donor, sizeof before);
    assert(CopyDamageId(&copy, 100, 1400) == 100);
    for (unsigned i = 1; i < 19; ++i)
    {
        if (i == 10) continue;
        assert(CopyDamageSet(&copy, i * 4, i + 1));
        CopyDamageBuild(&copy, donor, 1400);
        assert(copy.row[0] == 1400 && copy.row[i] == i + 1);
        assert(CopyDamageId(&copy, 100, 1400) == 1400);
    }
    assert(!CopyDamageSet(&copy, 0, 5) && !CopyDamageSet(&copy, 40, 5) && !CopyDamageSet(&copy, 76, 5));
    assert(!CopyDamageSet(&copy, 9, 5));
    CopyDamageBuild(&copy, other, 1400);
    assert(copy.row[10] == other[10] && copy.row[18] == 19);
    assert(CopyDamageId(&sibling, 100, 1401) == 100);
    for (unsigned i = 1; i < 19; ++i)
    {
        CopyDamageReset(&copy, i * 4);
        CopyDamageBuild(&copy, other, 1400);
        assert(copy.row[i] == other[i]);
    }
    assert(CopyDamageId(&copy, 200, 1400) == 200);
    assert(memcmp(before, donor, sizeof before) == 0);
}
