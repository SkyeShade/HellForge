/* The Armory preview's fit (preview_fit.c) over a stand-in for the game's update, which fits to its own box on a size
 * of 0 and on a change of view kind, as the game does. A paint picked in CUSTOMIZE changes the kind: the item must
 * keep its set_preview_fit, on the new kind's box. Included by stats_test.c. */

static float g_pftBox[8]; /* the game's box size by view kind */
static float g_pftCamera; /* the size the update last placed its camera on */
static int g_pftUpdates;
static void PftUpdate(uint8_t* preview, uint32_t unit, float dt)
{
    (void)unit, (void)dt;
    uint32_t* asked = (uint32_t*)(preview + PREVIEW_FIT_KIND);
    uint32_t* shown = (uint32_t*)(preview + 0x7D8);
    float* size = (float*)(preview + PREVIEW_FIT_SIZE);
    if (*size == 0 || *asked != *shown)
    {
        const float centre[3] = {0, 0, 1};
        *size = g_pftBox[*asked & 7];
        memcpy(preview + PREVIEW_FIT_CENTRE, centre, sizeof centre);
    }
    *shown = *asked;
    g_pftCamera = *size;
    g_pftUpdates++;
}

/* Only a mod's fit makes HellForge touch the preview: an item without one runs the game's update once and keeps the
 * box the game holds. The item after a fitted one gets the game's own box back. */
static void PftUnfitted(uint8_t* preview, HfMod* mod, const HfPreviewFit* fit)
{
    float* size = (float*)(preview + PREVIEW_FIT_SIZE);
    const uint32_t fitted = 0x1234u, plain = 0x5678u, plainToo = 0x9ABCu;
    *(uint32_t*)(preview + PREVIEW_FIT_ITEM) = plain;
    *size = 3; /* the game's one fit per kind, from an item before */
    g_pftUpdates = 0;
    for (int i = 0; i < 2 * PREVIEW_FIT_REFITS; i++) PreviewFitDetour(preview, 0, 0.016f);
    assert(g_previewFitRefits == 0 && *size == 3 && g_pftUpdates == 2 * PREVIEW_FIT_REFITS);

    assert(ApiSetPreviewFit(mod, fitted, fit) == 0 && g_previewFitRefits == 0); /* another item's fit: the shown one stays */
    *(uint32_t*)(preview + PREVIEW_FIT_ITEM) = fitted;
    PreviewFitDetour(preview, 0, 0.016f);
    assert(*size == 8);
    *(uint32_t*)(preview + PREVIEW_FIT_ITEM) = plain; /* left before its refits were done */
    for (int i = 0; i < PREVIEW_FIT_REFITS; i++) PreviewFitDetour(preview, 0, 0.016f);
    assert(g_previewFitRefits == 0 && *size == 4);
    *size = 3;
    *(uint32_t*)(preview + PREVIEW_FIT_ITEM) = plainToo; /* and the one after that is the game's again */
    PreviewFitDetour(preview, 0, 0.016f);
    assert(g_previewFitRefits == 0 && *size == 3);

    *(uint32_t*)(preview + PREVIEW_FIT_ITEM) = fitted; /* the fit taken away while its item is shown */
    PreviewFitDetour(preview, 0, 0.016f);
    assert(*size == 8 && ApiSetPreviewFit(mod, fitted, NULL) == 0);
    PreviewFitDetour(preview, 0, 0.016f);
    assert(*size == 4);
    while (g_previewFitRefits > 0) PreviewFitDetour(preview, 0, 0.016f);
}

static void PreviewFitFixture(void)
{
    static HfMod mod;
    static uint8_t preview[0x900];
    const uint32_t item = 0x1234u, savedFits = g_previewFitCount, savedSeen = g_previewFitSeenCount;
    const PreviewFitUpdateFn savedOriginal = g_previewFitOriginal;
    const int savedLogs = g_previewFitLogs;
    float* size = (float*)(preview + PREVIEW_FIT_SIZE);
    const float* centre = (const float*)(preview + PREVIEW_FIT_CENTRE);
    HfPreviewFit fit = {sizeof fit, 0.5f, {0, 0, 2}, 0, {0, 0, 0}};
    const int savedState = g_previewFitState;
    if (savedFits == 0) /* no mod has set a fit: nothing is hooked, or even looked at */
    {
        g_previewFitState = 0;
        InstallPreviewFit();
        assert(g_previewFitState == 0);
        g_previewFitState = savedState;
    }
    g_previewFitOriginal = PftUpdate;
    g_previewFitObject = NULL;
    g_pftBox[0] = 4, g_pftBox[3] = 2;
    memcpy(preview + PREVIEW_FIT_ITEM, &item, 4);
    assert(ApiSetPreviewFit(&mod, item, &fit) == 0);

    for (int i = 0; i < PREVIEW_FIT_REFITS; i++)
    {
        PreviewFitDetour(preview, 0, 0.016f);
        assert(g_pftCamera == *size); /* each refit frame shows the fitted box, not the game's */
    }
    assert(g_previewFitRefits == 0 && *size == 8 && centre[2] == -1); /* half as big, 2 m down */
    PreviewFitDetour(preview, 0, 0.016f);
    assert(g_previewFitRefits == 0 && *size == 8);

    /* a paint picked: the game fits to kind 3's box, a smaller one, and the item's fit goes onto that */
    *(uint32_t*)(preview + PREVIEW_FIT_KIND) = 3;
    PreviewFitDetour(preview, 0, 0.016f);
    assert(g_previewFitRefits == PREVIEW_FIT_REFITS - 1 && g_previewFitKind == 3 && *size == 4 && centre[2] == -1);
    while (g_previewFitRefits > 0) PreviewFitDetour(preview, 0, 0.016f);
    assert(*size == 4 && centre[2] == -1 && g_previewFitSeenCount == savedSeen + 2); /* a box kept per kind */
    *(uint32_t*)(preview + PREVIEW_FIT_KIND) = 0;
    PreviewFitDetour(preview, 0, 0.016f);
    assert(g_previewFitRefits == PREVIEW_FIT_REFITS - 1 && *size == 8);

    assert(ApiSetPreviewFit(&mod, item, NULL) == 0 && g_previewFitCount == savedFits);
    while (g_previewFitRefits > 0) PreviewFitDetour(preview, 0, 0.016f);
    PftUnfitted(preview, &mod, &fit);
    assert(g_previewFitCount == savedFits);
    g_previewFitSeenCount = savedSeen, g_previewFitRefits = 0, g_previewFitObject = NULL, g_previewFitLogs = savedLogs;
    g_previewFitOriginal = savedOriginal;
}
