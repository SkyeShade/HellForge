/* The results screen's price of an objective that pays for each difficulty level, such as Eradicate. The mission report
 * counts such an objective as the difficulty times how much of it was done, and the message in the mission shows that,
 * but the screen (ComputeMissionRating, 0x19C4E70) adds its price once. This makes the screen's sum the one the backend
 * pays by. Included after render_guards.c: AllocateNearGame, PinMatches, JournalPut, CgJump, Note, g_build. */

/* A main objective's price is in edi (XP) and ecx (requisition) here, added to what the mission can pay and then, when it
 * was done, to what it paid. r14 is the objective's own reward row: 0 for one that pays the same on every level. */
#define RS_SITE 0x19C5681u
#define RS_BACK 0x19C5687u
static const uint8_t kRsPin[] = {0x01,0xbe,0x58,0xc0,0x01,0x00, 0x01,0x8e,0x60,0xc0,0x01,0x00, 0x41,0x80,0x7d,0x08,0x00};
static int g_rsState; /* 0 waiting for game.dll's code, 1 installed, -1 not */
static ULONGLONG g_rsLoadedAt;

static int RsInReach(uintptr_t from, uintptr_t to)
{
    int64_t away = (int64_t)to - (int64_t)from;
    return away < 0x7FFF0000 && away > -0x7FFF0000;
}

/* Both amounts times the mission's level, then the moved instruction. rax and the flags are free here. */
static void RsCave(uint8_t* c, uintptr_t game)
{
    static const uint8_t scale[] = {
        0x41,0x83,0x3e,0x00,           /* cmp dword [r14], 0 */
        0x74,0x13,                     /* je add */
        0x48,0x8b,0x44,0x24,0x48,      /* mov rax, [rsp+0x48] (the mission) */
        0x0f,0xb6,0x40,0x09,           /* movzx eax, byte [rax+9] (its level) */
        0x85,0xc0,                     /* test eax, eax */
        0x74,0x06,                     /* je add */
        0x0f,0xaf,0xf8,                /* imul edi, eax */
        0x0f,0xaf,0xc8,                /* imul ecx, eax */
        0x01,0xbe,0x58,0xc0,0x01,0x00  /* add: add [rsi+0x1C058], edi */
    };
    memcpy(c, scale, sizeof scale);
    CgJump(c + sizeof scale, game + RS_BACK);
}

static int ResultsScaleInstallAt(uintptr_t game)
{
    uint8_t* cave = AllocateNearGame(game, 0x1000);
    if (cave == NULL || !RsInReach((uintptr_t)cave, game + RS_SITE)) return 0;
    RsCave(cave, game);
    DWORD previous;
    VirtualProtect(cave, 0x1000, PAGE_EXECUTE_READ, &previous);
    FlushInstructionCache(GetCurrentProcess(), cave, 0x1000);
    uint8_t jump[6] = {0xe9, 0, 0, 0, 0, 0x90};
    int32_t rel = (int32_t)((intptr_t)cave - (intptr_t)(game + RS_SITE + 5));
    memcpy(jump + 1, &rel, 4);
    return !JournalPut(game + RS_SITE, jump, sizeof jump);
}

/* After the game loaded. game.dll's code is decoded some time after; a minute later it never will be the reviewed one. */
static void ResultsScaleInstall(void)
{
    if (g_rsState != 0) return;
    uintptr_t game = strcmp(g_build, "25480438") ? 0 : ApiModuleBase("game.dll", NULL);
    if (game == 0 || !PinMatches(game + RS_SITE, kRsPin, sizeof kRsPin))
    {
        if (g_rsLoadedAt == 0) g_rsLoadedAt = GetTickCount64();
        if (GetTickCount64() - g_rsLoadedAt < 60000) return;
        g_rsState = -1;
        Note("results screen: not changed; its code is not the reviewed one, so it shows an objective paid by level once");
        return;
    }
    g_rsState = ResultsScaleInstallAt(game) ? 1 : -1;
    Note(g_rsState == 1 ? "results screen: an objective paid by level counts for each level, as it is paid"
        : "results screen: not changed; no code could be placed near game.dll");
}
