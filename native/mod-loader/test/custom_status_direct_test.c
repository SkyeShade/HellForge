#include <stddef.h>
// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include "../custom_status_direct.h"

int main(void)
{
    const int original = 1, replacement = 2;
    uint64_t serial = 0;
    const HfhdSource stock = HfhdRefresh((HfhdSource){0}, 40, NULL, &serial);
    assert(HfhdSame(stock, HfhdRefresh(stock, 40, NULL, &serial)) && serial == 1);
    const HfhdSource copied = HfhdRefresh((HfhdSource){0}, 41, &original, &serial);
    assert(!HfhdSame(stock, copied) && copied.generation == 2);
    const HfhdSource retired = HfhdRefresh(copied, 0, NULL, &serial);
    assert(!retired.generation);
    const HfhdSource revived = HfhdRefresh(retired, 41, &original, &serial);
    assert(revived.generation == 3);
    const HfhdSource replaced = HfhdRefresh(revived, 41, &replacement, &serial);
    assert(replaced.generation == 4);
    HfhdReceipt hit = {copied, 7, 8, 351, 12};
    assert(HfhdReceivable(&hit, 7, copied));
    assert(!HfhdReceivable(&hit, 7, revived) && !HfhdReceivable(&hit, 7, replaced));
    assert(!HfhdReceivable(&hit, 8, copied) && !HfhdReceivable(&hit, 7, stock));
    hit.target = 0;
    assert(!HfhdReceivable(&hit, 7, copied));
    serial = UINT64_MAX;
    assert(!HfhdRefresh(stock, 390, NULL, &serial).generation);
}
