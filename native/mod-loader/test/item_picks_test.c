/* Included by stats_test.c: an item's picks (item_picks.c) against a synthetic customization manager (a weapon's, a
 * paint on an item with no customization record, a new entry), and a mod weapon's ammunition default
 * (registry_load.c GiveAmmunition). */
static struct { uint8_t* store; uint32_t weapon, item, slot, pickTemplate, calls; uint8_t refresh; } g_wpCall;
static void WpFakeEquip(uint8_t* store, uint32_t weapon, uint32_t item, uint32_t slot, uint32_t pickTemplate, uint8_t refresh)
{
    g_wpCall.store = store; g_wpCall.weapon = weapon; g_wpCall.item = item; g_wpCall.slot = slot;
    g_wpCall.pickTemplate = pickTemplate; g_wpCall.refresh = refresh; g_wpCall.calls++;
}

static void ItemPicksFixture(void)
{
    uint8_t* game = (uint8_t*)VirtualAlloc(NULL, ATT_TABLE + 0x1000, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t* manager = (uint8_t*)VirtualAlloc(NULL, WP_STORE + WP_ENTRIES * WP_ENTRY, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t* gameState = (uint8_t*)VirtualAlloc(NULL, EVT_STATE_AT + 0x100, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    assert(game && manager && gameState);
    uintptr_t at = (uintptr_t)manager; memcpy(game + WP_MANAGER, &at, 8);
    at = (uintptr_t)gameState; memcpy(game + EVT_STATE_GAME, &at, 8);
    uint32_t ship = HF_STATE_SHIP, mission = HF_STATE_MISSION;
    memcpy(gameState + EVT_STATE_AT, &ship, 4);
    /* two weapons' entries: one never customized (template -1), one showing template 2 with an ammunition pick */
    uint8_t* store = manager + WP_STORE;
    uint32_t fresh = 0x7E57u, worn = 0x1111u, none = 0xFFFFFFFFu, second = 1, picked = 0xA0000016u;
    memcpy(store + 3 * WP_ENTRY, &fresh, 4); memcpy(store + 3 * WP_ENTRY + 8, &none, 4);
    memcpy(store + 5 * WP_ENTRY, &worn, 4); memcpy(store + 5 * WP_ENTRY + 8, &second, 4);
    memcpy(store + 5 * WP_ENTRY + WP_PICKS + 4 * (WP_SLOTS * 1 + 6), &picked, 4);
    uint32_t bare = 0x3333u; /* an entry with no loadout record, so no customization record */
    memcpy(store + 7 * WP_ENTRY, &bare, 4); memcpy(store + 7 * WP_ENTRY + 8, &none, 4);
    /* the game's items: an ammunition item (slot 6), a magazine (slot 5), an optic (slot 2) and a paint (slot 3) */
    static uint8_t items[4 * ATT_ITEM];
    static uint32_t ammoSlot = 6, magazineSlot = 5, opticSlot = 2, paintSlot = 3;
    uint32_t ammo = 0xA0000006u, magazine = 0xA0000005u, optic = 0xA0000002u, paint = 0xA0000003u, one = 1;
    memcpy(items + 8, &ammo, 4); at = (uintptr_t)&ammoSlot; memcpy(items + 0x30, &at, 8); memcpy(items + 0x38, &one, 4);
    memcpy(items + ATT_ITEM + 8, &magazine, 4); at = (uintptr_t)&magazineSlot; memcpy(items + ATT_ITEM + 0x30, &at, 8); memcpy(items + ATT_ITEM + 0x38, &one, 4);
    memcpy(items + 2 * ATT_ITEM + 8, &optic, 4); at = (uintptr_t)&opticSlot; memcpy(items + 2 * ATT_ITEM + 0x30, &at, 8); memcpy(items + 2 * ATT_ITEM + 0x38, &one, 4);
    static struct { uint8_t* items; uint32_t count; uint32_t pad; } block;
    memcpy(items + 3 * ATT_ITEM + 8, &paint, 4); at = (uintptr_t)&paintSlot; memcpy(items + 3 * ATT_ITEM + 0x30, &at, 8); memcpy(items + 3 * ATT_ITEM + 0x38, &one, 4);
    block.items = items; block.count = 4;
    at = (uintptr_t)&block; memcpy(game + ATT_TABLE, &at, 8); memcpy(game + ATT_COUNT, &one, 4);
    /* the two weapons' loadout records, entities and customization records: both have the ammunition as their default
     * in slot 6, which the player may not change; the first lets the player change the paint and the optic, the other
     * the magazine */
    uint32_t loadoutSlots = SlotsOf(REG_LOADOUT), customSlots = SlotsOf(REG_CUSTOMIZATION);
    assert(loadoutSlots >= 2 && customSlots != 0);
    uint8_t* entityState = (uint8_t*)VirtualAlloc(NULL, REG_TABLES + 8 * (REG_CUSTOMIZATION + 1), MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    uint8_t* loadout = (uint8_t*)calloc(1, (size_t)loadoutSlots * 16 + (size_t)REG_LOADOUT_RECORDS * REG_LOADOUT_STRIDE);
    uint8_t* custom = (uint8_t*)calloc(1, (size_t)customSlots * 16 + 2 * (size_t)REG_CUSTOMIZATION_STRIDE);
    assert(entityState && loadout && custom);
    at = (uintptr_t)entityState; memcpy(game + REG_STATE_GLOBAL, &at, 8);
    at = (uintptr_t)loadout; memcpy(entityState + REG_TABLES + 8 * REG_LOADOUT, &at, 8);
    at = (uintptr_t)custom; memcpy(entityState + REG_TABLES + 8 * REG_CUSTOMIZATION, &at, 8);
    uint64_t entities[2] = {0x7E57000000000001ull, 0x1111000000000001ull};
    uint32_t ids[2] = {fresh, worn};
    uint32_t defaults[2][4] = {{3, 0x80FBE63Du, 6, ammo}, {6, ammo, 0, 0}}, changeable[2][2] = {{3, 2}, {5, 0}};
    for (uint32_t k = 0; k < 2; k++)
    {
        memcpy(loadout + 16 * k, &entities[k], 8); memcpy(loadout + 16 * k + 8, &k, 4);
        memcpy(loadout + (size_t)loadoutSlots * 16 + (size_t)k * REG_LOADOUT_STRIDE, &ids[k], 4);
        uint8_t* row = custom + 16 * (size_t)(entities[k] % customSlots);
        assert(*(uint64_t*)row == 0);
        memcpy(row, &entities[k], 8); memcpy(row + 8, &k, 4);
        uint8_t* record = custom + (size_t)customSlots * 16 + (size_t)k * REG_CUSTOMIZATION_STRIDE;
        memcpy(record, defaults[k], sizeof defaults[k]); memcpy(record + REG_SLOTS_AT, changeable[k], sizeof changeable[k]);
    }
    /* two more items with loadout records and no entry or customization record: a secondary's card, and one of the
     * game's own support weapons */
    uint32_t card = 0x4444u, support = 0x5555u, secondaryType = 3, supportType = 2;
    uint8_t* recs = loadout + (size_t)loadoutSlots * 16;
    memcpy(recs + 2 * REG_LOADOUT_STRIDE, &card, 4); memcpy(recs + 2 * REG_LOADOUT_STRIDE + 4, &secondaryType, 4);
    memcpy(recs + 3 * REG_LOADOUT_STRIDE, &support, 4); memcpy(recs + 3 * REG_LOADOUT_STRIDE + 4, &supportType, 4);
    CatalogueLayout savedCatalogue = g_catalogue;
    g_catalogue = (CatalogueLayout)MOVE_LAYOUT(MOVE_CATALOGUE_OLD, MOVE_ITEMS_OLD);

    uintptr_t savedGame = g_game;
    WpEquipFn savedEquip = g_wpEquip;
    g_game = (uintptr_t)game;
    g_wpEquip = NULL;
    HfMod* mod = &g_mods[0];
    assert(ApiSetItemPick(mod, fresh, 6, ammo) == 1); /* the game's call is not proven yet */
    g_wpEquip = WpFakeEquip;
    memset(&g_wpCall, 0, sizeof g_wpCall);

    /* reads: the template shown, the first for a weapon the game never customized, 0 for an unknown one */
    assert(ApiItemPick(mod, worn, 6) == picked && ApiItemPick(mod, fresh, 6) == 0 && ApiItemPick(mod, 0x2222u, 6) == 0);
    assert(ApiItemPick(mod, worn, WP_SLOTS) == 0 && ApiItemPick(mod, worn, 0) == 0); /* slots are 1 to 9 */
    /* refusals: another slot's item, slot 0, an unknown weapon or item */
    assert(ApiSetItemPick(mod, fresh, 6, magazine) == 1 && ApiSetItemPick(mod, fresh, 0, ammo) == 1);
    assert(ApiSetItemPick(mod, 0x2222u, 6, ammo) == 1 && ApiSetItemPick(mod, fresh, 6, 0x12345678u) == 1);
    assert(g_wpQueued == 0);
    /* a mod's attachment only on the weapons it is offered on */
    int savedCount = g_attachmentCount;
    memset(&g_attachments[0], 0, sizeof g_attachments[0]);
    g_attachments[0].id = 0xA77AC4EDu; g_attachments[0].state = 1; g_attachments[0].slot = 6;
    g_attachments[0].weapons[0] = fresh; g_attachments[0].weaponCount = 1;
    g_attachmentCount = 1;
    assert(ApiSetItemPick(mod, worn, 6, 0xA77AC4EDu) == 1);

    /* queued, then made on the game thread through the game's call, in the template shown */
    assert(ApiSetItemPick(mod, fresh, 6, 0xA77AC4EDu) == 0 && ApiSetItemPick(mod, worn, 6, ammo) == 0 && g_wpQueued == 2);
    assert(g_wpCall.calls == 0);
    ItemPicksTick((uintptr_t)game);
    assert(g_wpQueued == 0 && g_wpCall.calls == 2 && g_wpCall.store == store && g_wpCall.weapon == worn && g_wpCall.item == ammo &&
        g_wpCall.slot == 6 && g_wpCall.pickTemplate == 1 && g_wpCall.refresh == 1);
    /* in a mission too: the game's call does not check the state */
    memcpy(gameState + EVT_STATE_AT, &mission, 4);
    assert(ApiSetItemPick(mod, fresh, 6, ammo) == 0);
    ItemPicksTick((uintptr_t)game);
    assert(g_wpCall.calls == 3 && g_wpQueued == 0 && g_wpCall.weapon == fresh && g_wpCall.pickTemplate == 0);

    /* a vanilla item: the weapon's default of the slot always; any other only in a slot the player may change, once the
     * catalogue has it as the weapon's child; never on a weapon with no customization record */
    assert(ApiSetItemPick(mod, bare, 6, ammo) == 1 && ApiSetItemPick(mod, fresh, 2, optic) == 1);
    uint32_t children[3] = {WeaponChild(optic, fresh), WeaponChild(optic, worn), WeaponChild(magazine, fresh)}, listed = 3;
    for (uint32_t k = 0; k < 3; k++) memcpy(manager + g_catalogue.index + 24 * k + 4, &children[k], 4);
    memcpy(manager + g_catalogue.count, &listed, 4);
    assert(ApiSetItemPick(mod, worn, 2, optic) == 1 && ApiSetItemPick(mod, fresh, 5, magazine) == 1); /* not their slots */
    assert(g_wpQueued == 0 && ApiSetItemPick(mod, fresh, 2, optic) == 0);
    ItemPicksTick((uintptr_t)game);
    assert(g_wpCall.calls == 4 && g_wpCall.weapon == fresh && g_wpCall.item == optic && g_wpCall.slot == 2);

    /* an item with no customization record takes a paint only, in slot 3: a game paint or a mod's pattern */
    assert(ApiSetItemPick(mod, bare, 3, ammo) == 1 && ApiSetItemPick(mod, bare, 6, paint) == 1);
    g_attachments[0].slot = 3; /* now a pattern */
    assert(ApiSetItemPick(mod, bare, 3, paint) == 0 && ApiSetItemPick(mod, bare, 3, 0xA77AC4EDu) == 0);
    g_attachments[0].slot = 6;
    ItemPicksTick((uintptr_t)game);
    assert(g_wpCall.calls == 6 && g_wpCall.weapon == bare && g_wpCall.item == 0xA77AC4EDu && g_wpCall.slot == 3);
    /* an item the store has no entry for gets one of kind 3 on the game thread, in the first free place; a vanilla
     * support weapon gets none (its hellpod would give no pickup prompt), nor does an id with no loadout record */
    assert(ApiSetItemPick(mod, support, 3, paint) == 1 && ApiSetItemPick(mod, 0x6666u, 3, paint) == 1);
    assert(WpEntry((uintptr_t)game, card) == NULL && ApiSetItemPick(mod, card, 3, paint) == 0 && g_wpQueue[0].create == 1);
    ItemPicksTick((uintptr_t)game);
    uint8_t* made = WpEntry((uintptr_t)game, card);
    assert(made == store && *(const uint32_t*)(made + 4) == WP_KIND_OTHER && g_wpCall.calls == 7 && g_wpCall.weapon == card);
    assert(ApiSetItemPick(mod, card, 3, paint) == 0 && g_wpQueue[0].create == 0); /* the entry is there now */
    ItemPicksTick((uintptr_t)game);

    /* a mod weapon's ammunition: the default in slot 6 and a slot the player may change, once; no room, nothing */
    static uint8_t record[REG_SLOTS_AT + 40];
    memset(record, 0, sizeof record);
    uint32_t pairs[4] = {3, 0x80FBE63Du, 6, 0x5F6938E0u}, slots[2] = {3, 5};
    memcpy(record, pairs, sizeof pairs); memcpy(record + REG_SLOTS_AT, slots, sizeof slots);
    Weapon w;
    memset(&w, 0, sizeof w);
    w.ammunition = 0xA77AC4EDu;
    assert(GiveAmmunition(&w, record) == 1 && GiveAmmunition(&w, record) == 1);
    const uint32_t* now = (const uint32_t*)record;
    const uint32_t* list = (const uint32_t*)(record + REG_SLOTS_AT);
    assert(now[2] == 6 && now[3] == 0xA77AC4EDu && now[4] == 0 && list[0] == 3 && list[1] == 5 && list[2] == 6 && list[3] == 0);
    for (int k = 0; k < 10; k++) memcpy(record + REG_SLOTS_AT + 4 * k, &(uint32_t){k + 1 == 6 ? 7 : k + 1}, 4);
    memset(record + 8, 0, 8); /* the ammunition pair gone: room in the pairs, none in the slots */
    assert(GiveAmmunition(&w, record) == 0 && now[2] == 0);

    g_catalogue = savedCatalogue;
    free(custom);
    free(loadout);
    VirtualFree(entityState, 0, MEM_RELEASE);
    g_attachmentCount = savedCount;
    g_wpEquip = savedEquip;
    g_game = savedGame;
    VirtualFree(gameState, 0, MEM_RELEASE);
    VirtualFree(manager, 0, MEM_RELEASE);
    VirtualFree(game, 0, MEM_RELEASE);
}
