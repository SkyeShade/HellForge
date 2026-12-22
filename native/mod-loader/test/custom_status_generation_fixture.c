#define main PriorStatusFixture
#include "custom_status_loader_fixture.c"
#undef main

#ifndef HF_STATUS_BIND_BASE_SIZE
int main(void)
{
    fputs("RED: editor Stage cannot pin the source generation that native Apply must still see\n", stderr);
    return 7;
}
#else
#include <stdlib.h>

int main(void)
{
    HfMod editor = {"fixture.editor.generation", 1, 0, 0};
    const HfStatusBindingTarget slot = {sizeof slot, HF_STATUS_BIND_HIT, 10, 0, 0};
    HfStatusBindingValue staged = {.size = sizeof staged};
    acceptSource = 1;
    g_csReady = FixtureReady;
    g_csReadyGeneration = FixtureSourceGeneration;
    assert(ApiGetStatusBinding(&editor, &slot, &staged) && staged.source_generation == fixtureSourceGeneration);
    const uint64_t generation = staged.source_generation;
    fixtureSourceGeneration++;
    assert(!ApiPrepareStatusBinding(&editor, &slot, "", 0, generation, 0));
    assert(!ApiPrepareStatusBinding(&editor, &slot, "", 0, 0, 0));
    assert(ApiGetStatusBinding(&editor, &slot, &staged) && staged.source_generation == fixtureSourceGeneration);
    uint64_t receipt = ApiPrepareStatusBinding(&editor, &slot, "", 0, staged.source_generation, 0);
    assert(receipt && ApiFinishStatusBinding(&editor, receipt, 1) == HF_STATUS_SAVE_COMMITTED);

    HfMod author = {"fixture.reloaded.definition", 0, 0, 0};
    uint32_t old = FixtureDefineSavedStatus(&author);
    assert(old && CsForget(&author));
    uint32_t current = FixtureDefineSavedStatus(&author);
    assert(current && current != old);
    assert(!ApiPrepareStatusBinding(&editor, &slot, "fixture.reloaded.definition:mark", 1, staged.source_generation, old));
    assert(!ApiPrepareStatusBinding(&editor, &slot, "", 0, staged.source_generation, current));
    receipt = ApiPrepareStatusBinding(&editor, &slot, "fixture.reloaded.definition:mark", 1, staged.source_generation, current);
    assert(receipt && ApiFinishStatusBinding(&editor, receipt, 1) == HF_STATUS_SAVE_COMMITTED);

    void* prefix = calloc(1, HF_STATUS_BIND_BASE_SIZE);
    assert(prefix);
    *(uint32_t*)prefix = HF_STATUS_BIND_BASE_SIZE;
    /* ASan checks that the provider writes no optional tail into a real short caller allocation. */
    assert(ApiGetStatusBinding(&editor, &slot, prefix));
    assert(*(const uint32_t*)prefix == HF_STATUS_BIND_BASE_SIZE);
    free(prefix);

    g_csReadyGeneration = NULL;
    assert(ApiGetStatusBinding(&editor, &slot, &staged) && !staged.source_generation);
    assert(!ApiPrepareStatusBinding(&editor, &slot, "", 0, generation, 0));
    puts("PASS stale staged-source generation refused, refreshed selection succeeds, older caller prefix intact");
}
#endif
