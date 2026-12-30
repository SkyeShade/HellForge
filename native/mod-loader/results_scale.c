/* The results screen's price of an objective that pays for each difficulty level, such as Eradicate. The mission report
 * counts such an objective as the difficulty times how much of it was done, and the message in the mission shows that,
 * but the screen (ComputeMissionRating, 0x19C4E70) adds its price once. This makes the screen's sum the one the backend
 * pays by. Included after render_guards.c: AllocateNearGame, PinMatches, JournalPut, CgJump, Note, g_build. */

/* A main objective's price is in edi (XP) and ecx (requisition) here, added to what the mission can pay and then, when it
 * was done, to what it paid. r14 is the objective's own reward row: 0 for one that pays the same on every level. */
#define RS_SITE 0x19C5681u
#define RS_BACK 0x19C5687u
static const uint8_t kRsPin[] = {0x01,0xbe,0x58,0xc0,0x01,0x00, 0x01,0x8e,0x60,0xc0,0x01,0x00, 0x41,0x80,0x7d,0x08,0x00};

/* A killed Hive Lord's objective is not in the game's table of them, so the screen takes a side objective's price for it and
 * shows no icon. Here edx is an objective's id the table does not have, and r14 and rdi get the addresses of an empty reward
 * row's id and an empty icon: the Hive Lord gets its own. Its icon is in the game's atlas of the other objectives' icons. */
#define RS_HIVE_SITE 0x19C5295u
#define RS_HIVE_BACK 0x19C52A3u
#define RS_NO_ROW 0x32EF8C4u
#define RS_NO_ICON 0x32EF8B0u
#define RS_HIVE_OBJECTIVE 0x68BFBB59u
#define RS_HIVE_ROW 0xADDD8C40u /* mission_badge_kill_hive_lord */
#define RS_HIVE_ICON 0xA1C688573B970CB9ull
#define RS_HIVE_CAVE 0x80u      /* in the same page */
static const uint8_t kRsHivePin[] = {0x4c,0x8d,0x35,0x28,0xa6,0x92,0x01, 0x48,0x8d,0x3d,0x0d,0xa6,0x92,0x01, 0xeb,0x16};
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

/* lea r14, [row]; lea rdi, [icon]: they leave the flags as they are. */
static uint8_t* RsRowAndIcon(uint8_t* c, uintptr_t row, uintptr_t icon)
{
    int32_t rel = (int32_t)((intptr_t)row - (intptr_t)(c + 7));
    c[0] = 0x4c; c[1] = 0x8d; c[2] = 0x35;
    memcpy(c + 3, &rel, 4);
    rel = (int32_t)((intptr_t)icon - (intptr_t)(c + 14));
    c[7] = 0x48; c[8] = 0x8d; c[9] = 0x3d;
    memcpy(c + 10, &rel, 4);
    return c + 14;
}

/* The moved instructions (the empty row and icon), then the Hive Lord's in their place. */
static void RsHiveCave(uint8_t* c, uintptr_t game)
{
    static const uint32_t objective = RS_HIVE_OBJECTIVE, row = RS_HIVE_ROW;
    static const uint64_t icon = RS_HIVE_ICON;
    uint8_t* const own = c + 0x40;
    memcpy(own, &icon, 8);
    memcpy(own + 8, &row, 4);
    *c++ = 0x81; *c++ = 0xfa; /* cmp edx, objective */
    memcpy(c, &objective, 4);
    c = RsRowAndIcon(c + 4, game + RS_NO_ROW, game + RS_NO_ICON);
    *c++ = 0x75; *c++ = 14; /* jne past the next two */
    c = RsRowAndIcon(c, (uintptr_t)own + 8, (uintptr_t)own);
    CgJump(c, game + RS_HIVE_BACK);
}

/* A jump to the cave over the site's `length` bytes; the nops after it never run. */
static int RsPut(uintptr_t site, const uint8_t* cave, size_t length)
{
    uint8_t jump[16];
    memset(jump, 0x90, sizeof jump);
    int32_t rel = (int32_t)((intptr_t)cave - (intptr_t)(site + 5));
    jump[0] = 0xe9;
    memcpy(jump + 1, &rel, 4);
    return !JournalPut(site, jump, length);
}

/* 1 installed, 2 without the Hive Lord's price and icon (its code is not the reviewed one), 0 not. */
static int ResultsScaleInstallAt(uintptr_t game)
{
    uint8_t* cave = AllocateNearGame(game, 0x1000);
    if (cave == NULL || !RsInReach((uintptr_t)cave, game + RS_SITE) || !RsInReach((uintptr_t)cave, game + RS_NO_ROW)) return 0;
    RsCave(cave, game);
    RsHiveCave(cave + RS_HIVE_CAVE, game);
    DWORD previous;
    VirtualProtect(cave, 0x1000, PAGE_EXECUTE_READ, &previous);
    FlushInstructionCache(GetCurrentProcess(), cave, 0x1000);
    if (!RsPut(game + RS_SITE, cave, RS_BACK - RS_SITE)) return 0;
    return PinMatches(game + RS_HIVE_SITE, kRsHivePin, sizeof kRsHivePin) &&
        RsPut(game + RS_HIVE_SITE, cave + RS_HIVE_CAVE, RS_HIVE_BACK - RS_HIVE_SITE) ? 1 : 2;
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
    int installed = ResultsScaleInstallAt(game);
    g_rsState = installed ? 1 : -1;
    if (installed == 2) Note("results screen: a Hive Lord shows a side objective's price and no icon; its code is not the reviewed one");
    Note(g_rsState == 1 ? "results screen: an objective paid by level counts for each level, as it is paid"
        : "results screen: not changed; no code could be placed near game.dll");
}
