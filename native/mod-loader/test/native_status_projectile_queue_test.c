// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#include <assert.h>
#include <stdio.h>
#include "../native_status_projectile_queue.h"

static HfnqState queue;
static const HfmadExplosion a={{1,2,3},424,101,101,9};
static const HfmadExplosion b={{1,2,3},424,202,202,12};

static void FixtureAppend(const HfmadExplosion* expected,const HfmadExplosion* observed)
{
    const unsigned index=queue.pending;
    HfnqAppend(&queue,index,index+1,expected,observed,NULL);
}

int main(void)
{
    assert(HfnqIdle(8,0,8));
    assert(!HfnqIdle(9,1,9)); /* An in-flight foreign enqueue has not written yet. */
    assert(!HfnqIdle(8,0,10)); /* A complete overlapping enqueue cannot borrow an identical prefix. */
    HfnqSync(&queue,100,1,0);
    FixtureAppend(&a,&a);
    FixtureAppend(&b,&b);
    assert(HfnqOpen(&queue,2));
    assert(HfnqTake(&queue,0,&a,NULL));
    assert(HfnqTake(&queue,1,&b,NULL));
    HfnqClose(&queue,0);
    assert(!queue.pending && !queue.wave);

    FixtureAppend(&a,&a);
    FixtureAppend(&b,&b);
    assert(HfnqOpen(&queue,1) && HfnqTake(&queue,0,&a,NULL));
    FixtureAppend(&a,&a); /* Even an append after the last inner call is still in the old physical layout. */
    HfnqClose(&queue,2);
    assert(HfnqOpen(&queue,2));
    assert(HfnqTake(&queue,0,&b,NULL) && HfnqTake(&queue,1,&a,NULL));
    HfnqClose(&queue,0);

    FixtureAppend(NULL,&a); /* A foreign caller can enqueue the same row without yielding a receipt. */
    FixtureAppend(&a,&b); /* A credited row that disagrees with its admitted source yields no receipt. */
    HfmadExplosion missing=a;
    missing.source=0;
    FixtureAppend(&missing,&missing);
    assert(HfnqOpen(&queue,3));
    assert(!HfnqTake(&queue,0,&a,NULL) && !HfnqTake(&queue,1,&b,NULL) && !HfnqTake(&queue,2,&missing,NULL));
    HfnqClose(&queue,0);

    FixtureAppend(&a,&a);
    assert(HfnqOpen(&queue,1) && HfnqTake(&queue,0,&a,NULL));
    assert(!HfnqTake(&queue,0,&a,NULL));
    HfnqClose(&queue,0);

    FixtureAppend(&a,&a);
    FixtureAppend(&b,&b);
    assert(HfnqOpen(&queue,1) && HfnqTake(&queue,0,&a,NULL));
    HfnqClose(&queue,2); /* No matching stock compaction: discard conditional witnesses. */
    assert(HfnqOpen(&queue,2) && !HfnqTake(&queue,0,&a,NULL) && !HfnqTake(&queue,1,&b,NULL));
    HfnqClose(&queue,0);

    FixtureAppend(&a,&a);
    assert(HfnqOpen(&queue,1) && !HfnqOpen(&queue,1)); /* Nested gather invalidates ambiguous observations. */
    assert(!HfnqTake(&queue,0,&a,NULL));
    HfnqClose(&queue,0);
    FixtureAppend(&a,&a);
    HfnqSync(&queue,101,1,1); /* A recycled manager/address cannot transfer a ticket to a new mission. */
    assert(HfnqOpen(&queue,1) && !HfnqTake(&queue,0,&a,NULL));
    HfnqClose(&queue,0);
    /* The same builder queues the authored expiry carrier, including a native
     * zero-credit solo tuple already verified by the producer-side owner gate. */
    const HfmadExplosion solo={{1,2,3},423,639,596,0};
    HfmadExplosion wrong=solo;
    wrong.owner=UINT32_MAX;
    FixtureAppend(NULL,&solo); /* The same bytes from a caller without admitted origin. */
    FixtureAppend(&wrong,&wrong); /* No native owner is never an admitted tuple. */
    FixtureAppend(&solo,&solo);
    assert(HfnqOpen(&queue,3) && !HfnqTake(&queue,0,&solo,NULL) && !HfnqTake(&queue,1,&wrong,NULL));
    if (!HfnqTake(&queue,2,&solo,NULL)) {
        fputs("RED: the admitted solo carrier lost the launcher 639, owner 596, zero-credit tuple\n",stderr);
        return 1;
    }
    assert(!HfnqTake(&queue,2,&solo,NULL));
    HfnqClose(&queue,0);
    puts("projectile explosion observer: one-shot exact receipts, stock passthrough, tail and reset passed");
}
