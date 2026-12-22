// SPDX-License-Identifier: GPL-3.0-or-later
#include <assert.h>
#include "custom_status_blast_status.h"

int main(void)
{
    bool seen = false;
    int hit = 0, unrelated = 0;
    assert(!HfbsAccepted(&hit, &unrelated, &seen) && !seen);
    assert(HfbsAccepted(&hit, &hit, &seen) && seen);
    assert(!HfbsAccepted(&hit, &hit, &seen));
    static HfbsBatch batch;
    HfbsAdd(&batch, (HfbsTarget){7, 12, 1.f});
    HfbsAdd(&batch, (HfbsTarget){7, 12, 1.f});
    HfbsAdd(&batch, (HfbsTarget){9, 4, 1.f});
    HfbsAdd(&batch, (HfbsTarget){0, 98, 1.f});
    HfbsAdd(&batch, (HfbsTarget){3, UINT32_MAX, 1.f});
    assert(batch.count == 2 && batch.targets[0].entity == 12 && batch.targets[1].entity == 4);
    HfbsAdd(&batch, (HfbsTarget){8, 12, 1.f});
    assert(batch.overflow && batch.count == 2);
    batch = (HfbsBatch){0};
    for (uint32_t i = 1; i <= HFBS_CAPACITY; ++i) HfbsAdd(&batch, (HfbsTarget){i, i, 1.f});
    assert(!batch.overflow && batch.count == HFBS_CAPACITY);
    HfbsAdd(&batch, (HfbsTarget){13, HFBS_CAPACITY + 1, 1.f});
    assert(batch.overflow && batch.count == HFBS_CAPACITY);
}
