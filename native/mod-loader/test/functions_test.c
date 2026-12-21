/* SDK 16 (functions.c, globals.c): on the mappings' build every name of the generated tables resolves, with the plan
 * full of names of its own besides, so a table longer than the loader's room cannot drop its last names. Included by
 * stats_test.c. */

static FnEntry g_fnsSaved[FN_MAX];
static GlEntry g_globalsSaved[GL_MAX];

static void FunctionsFixture(void)
{
    char build[sizeof g_build];
    memcpy(build, g_build, sizeof build);
    memcpy(g_fnsSaved, g_fns, sizeof g_fns);
    memcpy(g_globalsSaved, g_globals, sizeof g_globals);
    int fnCount = g_fnCount, fnMapped = g_fnMappedHere, glCount = g_globalCount, glMapped = g_globalsMappedHere;
    assert(g_fnPlanCount == 0 && g_glPlanCount == 0); /* no plan read yet: the fixture's own plan is the only one */

    char name[32], kind[] = "function", module[] = "game.dll", rva[] = "1000", hook[] = "0", code[] = "C3", gkind[] = "global";
    char* fn[6] = {kind, name, module, rva, hook, code};
    char* gl[6] = {gkind, name, module, rva, rva, code};
    for (int i = 0; i < FN_PLAN_MAX; i++) { snprintf(name, sizeof name, "PlanFunction%d", i); assert(FnPlanLine(fn, 6)); }
    for (int i = 0; i < GL_PLAN_MAX; i++) { snprintf(name, sizeof name, "PlanGlobal%d", i); assert(GlPlanLine(gl, 6)); }
    assert(g_fnPlanCount == FN_PLAN_MAX && g_glPlanCount == GL_PLAN_MAX);

    strcpy(g_build, SDK_FUNCTIONS_BUILD);
    g_fnCount = g_globalCount = 0;
    FnStart();
    assert(g_fnMappedHere && g_fnCount <= FN_MAX);
    for (const SdkFunction* f = kSdkFunctions; f->name != NULL; f++) assert(FnFind(f->name) != NULL && FnFind(f->name)->f->rva == f->rva);
    for (int i = 0; i < FN_PLAN_MAX; i++) assert(FnFind(g_fnPlan[i].name) == &g_fns[i]);
    strcpy(g_build, SDK_GLOBALS_BUILD);
    GlStart();
    assert(g_globalsMappedHere && g_globalCount <= GL_MAX);
    for (const SdkGlobal* g = kSdkGlobals; g->name != NULL; g++) assert(GlFind(g->name) != NULL && GlFind(g->name)->g->rva == g->rva);
    for (int i = 0; i < GL_PLAN_MAX; i++) assert(GlFind(g_glPlan[i].name) == &g_globals[i]);
    int fns = g_fnCount, globals = g_globalCount;

    memcpy(g_build, build, sizeof build);
    memcpy(g_fns, g_fnsSaved, sizeof g_fns);
    memcpy(g_globals, g_globalsSaved, sizeof g_globals);
    g_fnCount = fnCount; g_fnPlanCount = 0; g_fnMappedHere = fnMapped;
    g_globalCount = glCount; g_glPlanCount = 0; g_globalsMappedHere = glMapped;
    printf("PASS functions by name: all %d functions and %d globals resolve on the mappings' build, plans full\n", fns, globals);
}
