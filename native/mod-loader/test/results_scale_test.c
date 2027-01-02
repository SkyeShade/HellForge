/* The results screen's price per level (results_scale.c) on a synthetic game.dll image: the site's bytes are the game's,
 * between a start that sets the registers as the screen has them and an end that returns, so the cave is executed. */

#define RS_IMAGE 0x19C7000u
#define RS_THUNK 0x19C6000u
#define RS_TOTALS 0x1C058u /* +0 XP, +8 requisition */

#define RS_HIVE_THUNK 0x19C6100u

typedef const uint32_t* (*RsRowOf)(uint32_t objective, const uint64_t** icon);
typedef void (*RsAddPrice)(uint8_t* screen, const uint32_t* row, const uint8_t* mission, uint32_t experience);

/* The lookup of an objective's row as it starts and ends; the site's bytes are the game's. */
static RsRowOf RsHiveImage(uint8_t* image)
{
    static const uint8_t enter[] = {0x41,0x56, 0x57, 0x49,0x89,0xd0, 0x89,0xca}; /* push r14, rdi; mov r8, rdx; mov edx, ecx */
    static const uint8_t leave[] = {0x49,0x89,0x38, 0x4c,0x89,0xf0, 0x5f, 0x41,0x5e, 0xc3}; /* mov [r8], rdi; mov rax, r14; pop; ret */
    memcpy(image + RS_HIVE_THUNK, enter, sizeof enter);
    CgJump(image + RS_HIVE_THUNK + sizeof enter, (uintptr_t)image + RS_HIVE_SITE);
    memcpy(image + RS_HIVE_SITE, kRsHivePin, sizeof kRsHivePin);
    memcpy(image + RS_HIVE_SITE + sizeof kRsHivePin + 0x16, leave, sizeof leave);
    return (RsRowOf)(void*)(image + RS_HIVE_THUNK);
}

static void ResultsScaleFixture(void)
{
    uint8_t* image = (uint8_t*)VirtualAlloc(NULL, RS_IMAGE, MEM_RESERVE | MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    uint8_t* screen = (uint8_t*)calloc(1, RS_TOTALS + 0x10);
    assert(image != NULL && screen != NULL);
    uintptr_t game = (uintptr_t)image;
    static const uint8_t enter[] = {0x56, 0x57, 0x41,0x56, 0x48,0x83,0xec,0x50, /* push rsi, rdi, r14; sub rsp, 0x50 */
        0x48,0x89,0xce, 0x49,0x89,0xd6, 0x4c,0x89,0x44,0x24,0x48,               /* rsi = screen, r14 = row, [rsp+0x48] = mission */
        0x44,0x89,0xcf, 0x43,0x8d,0x0c,0x89};                                   /* edi = experience; ecx = 5 times that */
    static const uint8_t leave[] = {0x48,0x83,0xc4,0x50, 0x41,0x5e, 0x5f, 0x5e, 0xc3};
    memcpy(image + RS_THUNK, enter, sizeof enter);
    CgJump(image + RS_THUNK + sizeof enter, game + RS_SITE);
    memcpy(image + RS_SITE, kRsPin, sizeof kRsPin);
    assert(PinMatches(game + RS_SITE, kRsPin, sizeof kRsPin));
    memcpy(image + RS_BACK + 6, leave, sizeof leave); /* after the requisition's own add */
    assert(RsInReach(game, game + RS_SITE) && !RsInReach(game - 0x7FF00000u, game + RS_SITE) && !RsInReach(game + RS_SITE + 0x7FFF0000u, game + RS_SITE));

    RsRowOf rowOf = RsHiveImage(image);
    const uint32_t* noRow = (const uint32_t*)(void*)(game + RS_NO_ROW);
    const uint64_t *icon, *noIcon = (const uint64_t*)(void*)(game + RS_NO_ICON);
    RsAddPrice add = (RsAddPrice)(void*)(image + RS_THUNK);
    uint32_t* totals = (uint32_t*)(void*)(screen + RS_TOTALS);
    const uint32_t scaled = 0x154BD1BCu, flat = 0;
    uint8_t mission[16] = {0};
    mission[9] = 5;
    FlushInstructionCache(GetCurrentProcess(), image, RS_IMAGE);
    add(screen, &scaled, mission, 25);
    assert(totals[0] == 25 && totals[2] == 125); /* the game's own: once */
    assert(rowOf(RS_HIVE_OBJECTIVE, &icon) == noRow && icon == noIcon);
    image[RS_HIVE_SITE + 8] ^= 1; /* a game whose lookup is another: the prices per level are still installed */
    assert(ResultsScaleInstallAt(game) == 2 && image[RS_HIVE_SITE] == 0x4c);
    image[RS_HIVE_SITE + 8] ^= 1;
    memcpy(image + RS_SITE, kRsPin, sizeof kRsPin);
    memcpy(image + RS_BACK + 6, leave, sizeof leave);
    assert(ResultsScaleInstallAt(game) == 1);
    assert(!memcmp(image + RS_HIVE_BACK, kRsHivePin + 14, 2));
    assert(image[RS_SITE] == 0xe9 && image[RS_SITE + 5] == 0x90 && !memcmp(image + RS_BACK, kRsPin + 6, 6));
    FlushInstructionCache(GetCurrentProcess(), image, RS_IMAGE);

    assert(*rowOf(RS_HIVE_OBJECTIVE, &icon) == RS_HIVE_ROW && *icon == RS_HIVE_ICON);
    static const uint32_t others[] = {0, RS_HIVE_OBJECTIVE + 1, RS_HIVE_ROW};
    for (size_t i = 0; i < sizeof others / sizeof *others; i++) assert(rowOf(others[i], &icon) == noRow && icon == noIcon);

    static const struct { uint32_t row; uint8_t level; uint32_t experience, xp; } cases[] = {
        {0x154BD1BCu, 5, 25, 125}, {0xB7177842u, 3, 20, 60}, {0xBDA0B0B3u, 11, 25, 275}, {0x2C079C4Au, 1, 25, 25},
        {0, 5, 100, 100}, {0x154BD1BCu, 0, 25, 25}}; /* an ordinary objective, and a mission without a level, stay as they are */
    for (size_t i = 0; i < sizeof cases / sizeof *cases; i++)
    {
        totals[0] = 7; totals[2] = 9; /* what the rows before it came to */
        mission[9] = cases[i].level;
        add(screen, cases[i].row ? &cases[i].row : &flat, mission, cases[i].experience);
        assert(totals[0] == 7 + cases[i].xp && totals[2] == 9 + 5 * cases[i].xp);
    }
    free(screen);
    puts("PASS results screen: pinned, an objective paid by level counts for each level, an ordinary one once, and a Hive Lord has its own price and icon");
}
