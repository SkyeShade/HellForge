/* The results screen's price per level (results_scale.c) on a synthetic game.dll image: the site's bytes are the game's,
 * between a start that sets the registers as the screen has them and an end that returns, so the cave is executed. */

#define RS_IMAGE 0x19C7000u
#define RS_THUNK 0x19C6000u
#define RS_TOTALS 0x1C058u /* +0 XP, +8 requisition */

typedef void (*RsAddPrice)(uint8_t* screen, const uint32_t* row, const uint8_t* mission, uint32_t experience);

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

    RsAddPrice add = (RsAddPrice)(void*)(image + RS_THUNK);
    uint32_t* totals = (uint32_t*)(void*)(screen + RS_TOTALS);
    const uint32_t scaled = 0x154BD1BCu, flat = 0;
    uint8_t mission[16] = {0};
    mission[9] = 5;
    FlushInstructionCache(GetCurrentProcess(), image, RS_IMAGE);
    add(screen, &scaled, mission, 25);
    assert(totals[0] == 25 && totals[2] == 125); /* the game's own: once */
    assert(ResultsScaleInstallAt(game));
    assert(image[RS_SITE] == 0xe9 && image[RS_SITE + 5] == 0x90 && !memcmp(image + RS_BACK, kRsPin + 6, 6));
    FlushInstructionCache(GetCurrentProcess(), image, RS_IMAGE);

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
    puts("PASS results screen: pinned, an objective paid by level counts for each level, an ordinary one once");
}
