/* World calls (world_calls.c): the effects' table (kept through the first tick, found by owner, the one kept longest
 * stopped when it is full, forgotten with the game's state), another machine's effects on the wire and in the inbox,
 * find_entities' refusals, sides and order, and the Armory's selected item. No game is loaded here, so no effect plays: the
 * records are kept as a play keeps them. Included by stats_test.c. */

static void WcPut32(uint8_t* at, uint32_t value) { memcpy(at, &value, 4); }

static void WorldEffectsFixture(void)
{
    HfMod a = {0}, b = {0}; strcpy(a.id, "test.a"); strcpy(b.id, "test.b");
    uint32_t seen = g_wcStateSeen;
    DWORD thread = g_gameThread;
    LONG ticking = InterlockedExchange(&g_wcTicking, 1); /* the fixture runs the tick itself */
    g_gameThread = GetCurrentThreadId();
    memset(g_wcEffects, 0, sizeof g_wcEffects);

    /* an effect kept before the first tick stays: the play follows the game's state, so the tick finds nothing new */
    g_wcStateSeen = HF_STATE_MISSION;
    WcKeep(&a, (WcEffect){&a, 0, 0, 7, 100, 0});
    assert(g_wcStateSeen == HF_STATE_NONE && WcFind(&a, 0, 7) != NULL);
    WcTick(NULL, 0, NULL);
    assert(WcFind(&a, 0, 7) != NULL && WcFind(NULL, 0, 7) != NULL && WcFind(&b, 0, 7) == NULL && WcFind(&a, 5, 7) == NULL);

    /* only its mod stops it, once, on the game thread */
    assert(!ApiStopEffect(&b, 7, HF_EFFECT_STOP) && !ApiStopEffect(&a, 7, HF_EFFECT_DESTROY + 1));
    g_gameThread = GetCurrentThreadId() + 1;
    HfEffect effect = {sizeof effect};
    assert(!ApiStopEffect(&a, 7, HF_EFFECT_STOP) && !ApiPlayEffect(&a, &effect));
    g_gameThread = GetCurrentThreadId();
    assert(ApiStopEffect(&a, 7, HF_EFFECT_DESTROY) && !ApiStopEffect(&a, 7, HF_EFFECT_STOP));
    effect.size = 0;
    assert(!ApiPlayEffect(&a, NULL) && !ApiPlayEffect(&a, &effect));

    /* a full table: a new effect takes the place of the one kept longest, also after a slot was used again */
    for (uint32_t i = 1; i <= WC_EFFECTS; i++) WcKeep(&a, (WcEffect){&a, 0, 0, i, 1000 + i, 0});
    assert(ApiStopEffect(&a, 1, HF_EFFECT_STOP));
    WcKeep(&a, (WcEffect){&a, 0, 0, 300, 1300, 0}); /* the newest, in the first slot */
    WcKeep(&a, (WcEffect){&a, 0, 0, 301, 1301, 0});
    assert(WcFind(&a, 0, 2) == NULL && WcFind(&a, 0, 3) != NULL && WcFind(&a, 0, 300) != NULL && WcFind(&a, 0, 301) != NULL);

    /* another state: every effect is forgotten */
    g_wcStateSeen = HF_STATE_MISSION;
    WcTick(NULL, 0, NULL);
    assert(g_wcStateSeen == HF_STATE_NONE && WcFind(&a, 0, 3) == NULL && WcFind(&a, 0, 301) == NULL);

    /* the wire: another size or version is not read; a stop ends that machine's effect of the handle, no other's */
    WcWire wire = {WC_WIRE_VERSION, WC_OP_STOP, 0, 9, WC_NO_NETWORK, 0, HF_EFFECT_DESTROY, 0, {0}};
    assert(sizeof wire == 40);
    WcReceive(0x22, (const uint8_t*)&wire, sizeof wire - 1);
    wire.version++; WcReceive(0x22, (const uint8_t*)&wire, sizeof wire); wire.version--;
    assert(g_wcInboxCount == 0);
    WcKeep(NULL, (WcEffect){NULL, 0x22, 0, 9, 50, 0});
    WcKeep(NULL, (WcEffect){NULL, 0x33, 0, 9, 51, 0});
    WcReceive(0x22, (const uint8_t*)&wire, sizeof wire);
    assert(g_wcInboxCount == 1 && g_wcInbox[0].from == 0x22 && g_wcInbox[0].wire.handle == 9);
    WcTick(NULL, 0, NULL);
    assert(g_wcInboxCount == 0 && WcFind(NULL, 0x22, 9) == NULL && WcFind(NULL, 0x33, 9) != NULL);

    /* more messages than a frame's inbox holds: the rest is dropped and counted, and the tick empties both */
    for (int i = 0; i < WC_INBOX + 3; i++) WcReceive(0x33, (const uint8_t*)&wire, sizeof wire);
    assert(g_wcInboxCount == WC_INBOX && g_wcInboxDropped == 3);
    WcTick(NULL, 0, NULL);
    assert(g_wcInboxCount == 0 && g_wcInboxDropped == 0 && WcFind(NULL, 0x33, 9) == NULL);

    memset(g_wcEffects, 0, sizeof g_wcEffects);
    g_wcStateSeen = seen; g_gameThread = thread;
    InterlockedExchange(&g_wcTicking, ticking);
}

static void WorldCallsFixture(void)
{
    WorldEffectsFixture();

    /* find_entities: refused without a query, its size, a radius or room; nothing outside a mission; nearest first */
    HfMod a = {0}; strcpy(a.id, "test.a");
    HfEntityQuery q = {sizeof q, 0, {0, 0, 0}, 10.0f, 0, 0, 0};
    HfEntityQuery unsized = q, flat = q;
    unsized.size = 0; flat.radius = 0.0f;
    HfFoundEntity found[3] = {0};
    assert(!ApiFindEntities(&a, NULL, found, 3) && !ApiFindEntities(&a, &unsized, found, 3) && !ApiFindEntities(&a, &flat, found, 3));
    assert(!ApiFindEntities(&a, &q, NULL, 3) && !ApiFindEntities(&a, &q, found, 3));
    /* sides: a mask with the Helldivers' bit is friendly, any other mask hostile; no mask: hostile only for enemy types */
    assert(WcSide(0x1, 0) == HF_FIND_FRIENDLY && WcSide(0x3, 0) == HF_FIND_FRIENDLY && WcSide(0x4, 0) == HF_FIND_HOSTILE);
    assert(WcSide(0, 0) == HF_FIND_NEUTRAL && WcSide(0, kActEnemies[0]) == HF_FIND_HOSTILE);
    assert(WcAdmits(&q, HF_FIND_HOSTILE, 7, 4) && !WcAdmits(&q, HF_FIND_FRIENDLY, 7, 1)); /* sides 0: hostile */
    q.sides = HF_FIND_FRIENDLY | HF_FIND_NEUTRAL;
    assert(!WcAdmits(&q, HF_FIND_HOSTILE, 7, 4) && WcAdmits(&q, HF_FIND_FRIENDLY, 7, 1) && WcAdmits(&q, HF_FIND_NEUTRAL, 7, 0));
    q.sides = HF_FIND_ANY; q.resource = 9;
    assert(!WcAdmits(&q, HF_FIND_HOSTILE, 7, 4) && WcAdmits(&q, HF_FIND_HOSTILE, 9, 4));
    q.resource = 0; q.faction = 0x6;
    assert(WcAdmits(&q, HF_FIND_HOSTILE, 7, 4) && !WcAdmits(&q, HF_FIND_HOSTILE, 7, 8) && !WcAdmits(&q, HF_FIND_NEUTRAL, 7, 0));
    assert((HF_FIND_HOSTILE << 2) == HF_FOUND_HOSTILE && (HF_FIND_FRIENDLY << 2) == HF_FOUND_FRIENDLY && (HF_FIND_NEUTRAL << 2) == HF_FOUND_NEUTRAL);
    found[0].distance = 9.0f; found[1].distance = 2.5f; found[2].distance = 4.0f;
    found[0].entity = 1; found[1].entity = 2; found[2].entity = 3;
    qsort(found, 3, sizeof found[0], WcNearer);
    assert(found[0].entity == 2 && found[1].entity == 3 && found[2].entity == 1);

    /* the Armory's selection: three categories of 2, 3 and 4 items, the ids in one row */
    uint8_t* screen = calloc(1, WC_ARMORY_LIST + WC_LIST_IDS + 4 * WC_LIST_MAX);
    uintptr_t object[WC_ARMORY_SCREEN / 8 + 1] = {0};
    assert(screen != NULL && WcArmorySelected((uintptr_t)object) == 0); /* no screen */
    object[WC_ARMORY_SCREEN / 8] = (uintptr_t)screen;
    uint8_t* list = screen + WC_ARMORY_LIST;
    WcPut32(list + WC_LIST_CATEGORIES, 3);
    WcPut32(list + WC_LIST_COUNTS, 2); WcPut32(list + WC_LIST_COUNTS + 4, 3); WcPut32(list + WC_LIST_COUNTS + 8, 4);
    for (uint32_t i = 0; i < 9; i++) WcPut32(list + WC_LIST_IDS + 4 * i, 0x500 + i);
    WcPut32(list + WC_LIST_SELECTED, 1); WcPut32(list + WC_LIST_SELECTED + 4, 2);
    assert(WcArmorySelected((uintptr_t)object) == 0x504);
    WcPut32(list + WC_LIST_SELECTED, 0);
    assert(WcArmorySelected((uintptr_t)object) == 0x502);
    WcPut32(list + WC_LIST_SELECTED, 3); /* past the categories */
    assert(WcArmorySelected((uintptr_t)object) == 0);
    WcPut32(list + WC_LIST_SELECTED, 1); WcPut32(list + WC_LIST_SELECTED + 4, ~0u); /* nothing selected */
    assert(WcArmorySelected((uintptr_t)object) == 0);
    WcPut32(list + WC_LIST_SELECTED + 4, 2); WcPut32(list + WC_LIST_COUNTS, WC_LIST_MAX); /* a count past the ids */
    assert(WcArmorySelected((uintptr_t)object) == 0);
    free(screen);
}
