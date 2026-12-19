#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if __has_include("../custom_status_core.h")
#define HFS_REGISTRY_FIXTURE
#include "../custom_status_core.h"
#else
int main(void)
{
    fputs("RED: no independent SDK status definition or binding registry\n", stderr);
    return 1;
}
#endif

#ifdef HF_CUSTOM_STATUS_CORE
static HfsState state;
static int ownerA, ownerB, editor;

static HfsKey Key(unsigned kind, uint64_t source, unsigned slot)
{
    return (HfsKey){kind, source, slot};
}

int main(void)
{
    HfsState* s = &state;
    HfsKey hit = Key(1, 21, 0), splash = Key(2, 21, 0), area = Key(3, 21, 0), other = Key(2, 22, 0);
    unsigned a = HfsRegister(s, &ownerA, "fixture.a", "mark", "Mark", 2);
    unsigned b = HfsRegister(s, &ownerB, "fixture.b", "mark", "Mark", 3);
    assert(a && b && a != b && HfsDefinitionOf(s, "fixture.a:mark")->id == a);
    assert(!HfsRegister(s, &ownerA, "fixture.a", "mark", "Not replaced", 2));
    assert(!HfsRegister(s, &ownerA, "fixture.a", "bad:name", "", 2));
    assert(!HfsRegister(s, &ownerA, "fixture.a", "bad", "", 0));
    assert(HfsBind(s, hit, &ownerA, a, 100, 0));
    assert(HfsBind(s, splash, &ownerA, b, 50, 0));
    assert(HfsBind(s, area, &ownerA, a, 40, 0));
    assert(!HfsBind(s, hit, &ownerB, b, 80, 0));
    assert(!HfsBind(s, hit, &ownerA, b+100, 80, 0));
    assert(HfsRead(s, hit, 1)->id == a && HfsRead(s, splash, 1)->id == b);
    assert(HfsRead(s, area, 1)->id == a && !HfsRead(s, other, 1));
    assert(HfsBind(s, hit, &editor, b, 60, 1));
    assert(HfsRead(s, hit, 1)->id == a && HfsRead(s, hit, 0)->id == b);
    assert(HfsBind(s, hit, &editor, 0, 0, 1) && HfsRead(s, hit, 0)->id == 0);
    assert(HfsUnbind(s, hit, &editor, 1) && HfsRead(s, hit, 0)->id == a);

    HfsTarget emp = {9, 101}, second = {12, 202}, reused = {9, 303};
    assert(!HfsDeliver(s, hit, emp, 0, 5));
    assert(!HfsActive(s, emp, a, 5));
    assert(HfsDeliver(s, hit, emp, 1, 5));
    assert(HfsDeliver(s, splash, emp, 1, 5));
    if (HfsDeliver(s, area, second, 1, 6.5))
    {
        fputs("RED: direct dispatcher accepted an area without a live native field generation\n", stderr);
        return 1;
    }
    assert(!HfsActive(s, second, a, 6.5));
    assert(HfsDeliver(s, hit, second, 1, 6.5));
    assert(HfsActive(s, emp, a, 6.5) && HfsActive(s, emp, b, 6.5));
    assert(!HfsActive(s, reused, a, 6.5));
    HfsExpire(s, 7.0);
    assert(!HfsActive(s, emp, a, 7) && HfsActive(s, emp, b, 7));
    assert(HfsActive(s, second, a, 7));
    HfsForget(s, &ownerB);
    assert(!HfsDefinitionOf(s, "fixture.b:mark") && !HfsActive(s, emp, b, 7));
    assert(HfsActive(s, second, a, 7) && !HfsDeliver(s, splash, emp, 1, 7));
    HfsWorldEnd(s);
    assert(!HfsActive(s, second, a, 7) && HfsDefinitionOf(s, "fixture.a:mark"));
#ifdef HFS_AREA_DELIVERY
    HfsFieldKey first = {41, 100, 1}, reusedField = {41, 100, 2}, nextWorld = {41, 101, 1};
    assert(HfsAreaMade(s, area, first, 8));
    assert(!HfsAreaTick(s, nextWorld, emp, 1, 0.5f, 7));
    assert(!HfsAreaTick(s, first, emp, 0, 1, 7));
    assert(HfsAreaTick(s, first, emp, 1, 0.5f, 7));
    assert(HfsActive(s, emp, a, 7)->strength == 20);
    assert(HfsAreaTick(s, first, second, 1, 1, 7.5));
    HfsAreaRetire(s, first);
    assert(HfsAreaMade(s, area, reusedField, 9));
    assert(!HfsAreaTick(s, first, reused, 1, 1, 7.5));
    HfsAreaRetire(s, first); /* a stale retire cannot remove the same world's new field */
    assert(HfsAreaTick(s, reusedField, reused, 1, 1, 7.5));
    assert(HfsActive(s, emp, a, 8) && HfsActive(s, second, a, 8));
    assert(HfsAreaMade(s, area, nextWorld, 10));
    assert(!HfsAreaTick(s, nextWorld, emp, 1, 1, 10));
    HfsWorldEnd(s);
    assert(!HfsAreaTick(s, nextWorld, emp, 1, 1, 9));
    HfsKey thirdArea = Key(3, 25, 0);
    assert(HfsBind(s, thirdArea, &ownerB, a, 80, 0));
    HfsFieldKey thirdField = {42, 101, 4};
    assert(HfsAreaMade(s, thirdArea, thirdField, 11));
    HfsForget(s, &ownerB);
    if (HfsAreaTick(s, thirdField, reused, 1, 1, 10))
    {
        fputs("RED: removed binding owner still drives a live field\n", stderr);
        return 1;
    }
    assert(HfsDefinitionOf(s, "fixture.a:mark"));
#else
    fputs("RED: no field ID and world generation retained to deliver to actual live occupants\n", stderr);
    return 1;
#endif
    puts("Custom status core: registry, paths, binding overrides, authority, per-entity lifetime and unload passed.");
    return 0;
}
#endif
