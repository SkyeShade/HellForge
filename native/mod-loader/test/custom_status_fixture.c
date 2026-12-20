#include <assert.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

#if __has_include("../custom_status_core.h")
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
    HfsKey hit = Key(1, 21, 0), splash = Key(2, 21, 0), area = Key(HFS_NATIVE_AREA_KIND, 21, 0), other = Key(2, 22, 0);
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
    assert(!HfsActive(s,emp,a,5));
    assert(HfsPulseAtStrength(s,HfsRead(s,hit,0),emp,100,5));
    assert(HfsPulseAtStrength(s,HfsRead(s,splash,0),emp,50,5));
    assert(HfsPulseAtStrength(s,HfsRead(s,hit,0),second,100,6.5));
    assert(HfsActive(s,emp,a,6.5) && HfsActive(s,emp,b,6.5));
    assert(!HfsActive(s,reused,a,6.5));
    HfsExpire(s,7);
    assert(!HfsActive(s,emp,a,7) && HfsActive(s,emp,b,7));
    HfsForget(s,&ownerB);
    assert(!HfsDefinitionOf(s,"fixture.b:mark") && !HfsActive(s,emp,b,7));
    assert(HfsActive(s,second,a,7) && !HfsRead(s,splash,0));
    HfsExpire(s,8.5);
    assert(!HfsActive(s,second,a,8.5) && HfsDefinitionOf(s,"fixture.a:mark"));

    const HfsFieldKey field = {41,100,1}, reusedField = {41,100,2};
    assert(HfsAreaMadeWithChoices(s,area,field,8,NULL));
    assert(!HfsAreaMadeWithChoices(s,area,field,9,NULL));
    HfsAreaRetire(s,field);
    assert(HfsAreaMadeWithChoices(s,area,reusedField,9,NULL));
    HfsAreaRetire(s,field);
    assert(HfsAreaOf(s,reusedField) && !HfsAreaOf(s,field));
    HfsForget(s,&ownerA);
    assert(!HfsAreaOf(s,reusedField));
    puts("Custom status core: registry, binding overrides, per-entity lifetime and unload passed.");
    return 0;
}
#endif
