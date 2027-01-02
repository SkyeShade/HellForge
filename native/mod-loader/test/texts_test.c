/* The mods' texts by id (registry.c g_textBuckets): the same answers as a walk over every text, whatever shares an id or
 * a bucket, served or still staged, and while another thread adds more. Included by stats_test.c. */

/* The texts after the first count freed and forgotten, as no session does once they are served. */
static void TextsForget(int count)
{
    for (int i = count; i < g_textCount; i++) free(g_texts[i].text);
    g_textCount = count;
    memset((void*)g_textBuckets, 0, sizeof g_textBuckets);
    g_textsServed = 0;
    TextsPublish();
}

/* A text under this id. */
static void TextAs(uint32_t id, const char* text)
{
    const char* key = "test/texts";
    assert(AddText(text, key, (uint32_t)(Murmur64A(key, strlen(key)) >> 32) ^ id) == id);
}

/* ModTextOf and TextDetour answer what a walk over every text finds. */
static void TextsSameAsWalk(uint32_t id)
{
    const char *first = NULL, *newest = NULL;
    for (int i = 0; id != 0 && i < g_textCount && first == NULL; i++) if (g_texts[i].id == id) first = g_texts[i].text;
    for (int i = (int)g_textsServed - 1; i >= 0 && newest == NULL; i--) if (g_texts[i].id == id) newest = g_texts[i].text;
    assert(ModTextOf(id) == first);
    const char* answer = TextDetour(id, NULL, NULL, NULL);
    assert(newest != NULL ? answer == newest : answer[0] == 0);
}

static volatile LONG g_textsReading;
static DWORD WINAPI TextsReader(void* count)
{
    LONG wrong = 0;
    while (g_textsReading)
        for (uint32_t i = 0; i < (uint32_t)(uintptr_t)count; i++)
        {
            char want[32];
            snprintf(want, sizeof want, "text %u", i);
            const char* text = TextDetour(0x52000000u + i, NULL, NULL, NULL);
            wrong += text[0] != 0 && strcmp(text, want) != 0;
        }
    return (DWORD)wrong;
}

static void TextIndexFixture(void)
{
    int before = g_textCount;
    EngineTextFn engine = g_engineText;
    g_engineText = NULL; /* an id of no mod's answers "" */
    enum { IDS = 1500 };
    char text[32];
    for (uint32_t i = 0; i < 3 * IDS; i++) /* the last third give an id a second text; every third id shares one bucket */
    {
        uint32_t k = i % (2 * IDS);
        snprintf(text, sizeof text, "text %u", i);
        TextAs(k % 3 ? 0x51000000u + k : 0x51000000u + k * REG_TEXT_BUCKETS, text);
    }
    for (uint32_t k = 0; k < 2 * IDS + 10; k++) { TextsSameAsWalk(0x51000000u + k); TextsSameAsWalk(0x51000000u + k * REG_TEXT_BUCKETS); }
    TextsSameAsWalk(0);

    /* a live change's: a new version of a text and a new one, served only once it is made */
    int served = g_textCount;
    g_textsHeld = 1;
    TextAs(0x51000001u, "new version"); TextAs(0x5FFFFFFFu, "staged");
    assert(!strcmp(TextDetour(0x51000001u, NULL, NULL, NULL), "text 3001") && !strcmp(ModTextOf(0x51000001u), "text 1"));
    assert(TextDetour(0x5FFFFFFFu, NULL, NULL, NULL)[0] == 0 && !strcmp(ModTextOf(0x5FFFFFFFu), "staged"));
    for (int i = served; i < g_textCount; i++) free(g_texts[i].text);
    g_textCount = served; /* refused, as live_content.c drops them: the next change's take their places */
    TextAs(0x51000001u, "newer version"); TextAs(0x51000002u, "another");
    TextsPublish();
    assert(!strcmp(TextDetour(0x51000001u, NULL, NULL, NULL), "newer version") && !strcmp(ModTextOf(0x51000001u), "text 1"));
    TextsSameAsWalk(0x51000002u); TextsSameAsWalk(0x5FFFFFFFu);

    /* read while more are added: each answer is the text or, before it is in, none */
    g_textsReading = 1;
    HANDLE readers[2];
    for (int i = 0; i < 2; i++) assert((readers[i] = CreateThread(NULL, 0, TextsReader, (void*)(uintptr_t)IDS, 0, NULL)) != NULL);
    for (uint32_t i = 0; i < IDS; i++) { snprintf(text, sizeof text, "text %u", i); TextAs(0x52000000u + i, text); }
    g_textsReading = 0;
    for (int i = 0; i < 2; i++)
    {
        DWORD wrong = 1;
        WaitForSingleObject(readers[i], INFINITE);
        assert(GetExitCodeThread(readers[i], &wrong) && wrong == 0);
        CloseHandle(readers[i]);
    }
    for (uint32_t i = 0; i < IDS; i++) TextsSameAsWalk(0x52000000u + i);
    TextsForget(before);
    g_engineText = engine;
    puts("PASS mod texts: found by id as a walk finds them (shared ids, shared buckets, missing ids, staged and refused), while others are added");
}
