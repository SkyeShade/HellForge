/* SDK 23: an item's customization picks (item_pick, set_item_pick): a weapon's, or a pack's or emplacement's card's
 * paint. Included by attachments.c; its tick runs on attachments.c's game-thread update. game.dll 25480438: the
 * ItemCustomizationManager [game + 0x347CEF8] keeps at +0x178A4EC 512 entries of 0x94 bytes, {u32 item, u32 kind,
 * u32 template, u32 picks[3][10] by slot number, ...}. EquipCustomizationItem (0x1035370) is what the customize screen
 * calls: it stores the pick and, for kind 0 or 1, copies the weapon's picks into the loadout and sends it (0x1034180).
 * Calling it on the game thread keeps the game's own path; it does not check the game's state, so neither do we. Kind
 * as the entry builder (0x1034BD0) sets it: 0 primary, 1 secondary, 3 neither. An entry HellForge makes for an item the
 * game made none for is kind 3: kept, saved and shown (an Armory tile spawns with its paint, 0x878700), not sent.
 * Layout and reasons: docs/internals-customization.md "Item picks". */

#define WP_MANAGER 0x347CEF8u
#define WP_STORE 0x178A4ECu
#define WP_ENTRIES 512u
#define WP_ENTRY 0x94u
#define WP_PICKS 0x0Cu
#define WP_TEMPLATES 3u
#define WP_SLOTS 10u
#define WP_EQUIP 0x1035370u
#define WP_QUEUE 16
#define WP_KIND_OTHER 3u
#define WP_PAINT_SLOT 3u
#define WP_TYPE_SUPPORT 2u /* LoadoutEntryComponentData +4: 1 primary, 2 support, 3 secondary, 4 throwable */

static const uint8_t kWpEquipPin[27] = {0x40, 0x53, 0x57, 0x41, 0x56, 0x48, 0x81, 0xEC, 0x80, 0x00, 0x00, 0x00, 0x48, 0x8B,
    0x05, 0x8D, 0x6C, 0x60, 0x01, 0x48, 0x33, 0xC4, 0x48, 0x89, 0x44, 0x24, 0x58};

typedef void (*WpEquipFn)(uint8_t* store, uint32_t weapon, uint32_t item, uint32_t slot, uint32_t pickTemplate, uint8_t refresh);
static WpEquipFn g_wpEquip; /* the game's, once its bytes are the reviewed ones (a fixture sets its own) */

typedef struct WpRequest { HfMod* mod; uint32_t weapon, slot, item, create; } WpRequest;
static WpRequest g_wpQueue[WP_QUEUE];
static int g_wpQueued;
static SRWLOCK g_wpLock = SRWLOCK_INIT;

/* The manager's entry of a weapon, or NULL (no manager yet, or the weapon has none). */
static uint8_t* WpEntry(uintptr_t game, uint32_t weapon)
{
    uint8_t* manager = NULL;
    if (game == 0 || weapon == 0 || SafeRead(game + WP_MANAGER, &manager, 8) || manager == NULL) return NULL;
    uint8_t* store = manager + WP_STORE;
    for (uint32_t i = 0; i < WP_ENTRIES; i++)
    {
        uint32_t id;
        if (SafeRead((uintptr_t)(store + (size_t)i * WP_ENTRY), &id, 4)) return NULL;
        if (id == weapon) return store + (size_t)i * WP_ENTRY;
    }
    return NULL;
}

/* The template the entry shows (CYCLE WEAPON CONFIG 1..3), 0 when it has none yet (the game's defaults: -1). */
static uint32_t WpTemplate(const uint8_t* entry)
{
    uint32_t t;
    memcpy(&t, entry + 8, 4);
    return t < WP_TEMPLATES ? t : 0;
}

static uint32_t ApiItemPick(HfMod* mod, uint32_t weapon, uint32_t slot)
{
    const uint8_t* entry = g_wpEquip != NULL && slot != 0 && slot < WP_SLOTS ? WpEntry(g_game, weapon) : NULL; /* slots 1 to 9, as set_item_pick */
    if (entry == NULL) return 0;
    uint32_t item;
    memcpy(&item, entry + WP_PICKS + 4u * (WP_SLOTS * WpTemplate(entry) + slot), 4);
    return item;
}

/* The item's loadout record: 1 with its type and whether it is one of the game's own records, 0 when it has none. */
static int WpLoadout(uint32_t item, uint32_t* type, int* vanilla)
{
    uint32_t count = 0;
    uint8_t* loadout = LoadoutTable(EntityState(), &count);
    if (loadout == NULL || item == 0) return 0;
    const uint8_t* records = loadout + (size_t)SlotsOf(REG_LOADOUT) * 16;
    for (uint32_t r = 0; r < count; r++)
    {
        uint32_t id;
        memcpy(&id, records + (size_t)r * REG_LOADOUT_STRIDE, 4);
        if (id != item) continue;
        memcpy(type, records + (size_t)r * REG_LOADOUT_STRIDE + 4, 4);
        *vanilla = r < REG_LOADOUT_RECORDS;
        return 1;
    }
    return 0;
}

/* The weapon's customization record (component 271) in the table the game reads now, or NULL: the one its armory
 * entity's row names. */
static const uint8_t* WpRecord(uint32_t weapon)
{
    uint8_t* state = EntityState();
    uint32_t count = 0, slots = SlotsOf(REG_CUSTOMIZATION);
    uint8_t* loadout = LoadoutTable(state, &count);
    uint8_t* table = StatePointer(state, REG_TABLES + 8 * REG_CUSTOMIZATION);
    if (loadout == NULL || table == NULL || slots == 0) return NULL;
    const uint8_t* records = loadout + (size_t)SlotsOf(REG_LOADOUT) * 16;
    for (uint32_t r = 0; r < count; r++)
    {
        uint32_t id, record;
        memcpy(&id, records + (size_t)r * REG_LOADOUT_STRIDE, 4);
        if (id != weapon) continue;
        uint64_t entity = ArmoryEntity(loadout, r);
        const uint8_t* row = entity != 0 ? FindRow(table, slots, 16, entity) : NULL;
        if (row == NULL) return NULL;
        memcpy(&record, row + 8, 4);
        return table + (size_t)slots * 16 + (size_t)record * REG_CUSTOMIZATION_STRIDE;
    }
    return NULL;
}

/* Whether the game's catalogue has the item as a child of the weapon, WeaponChild(item, weapon): the customize screen
 * offers a weapon's vanilla items from those (0x1493770). */
static int WpCatalogued(uintptr_t game, uint32_t weapon, uint32_t item)
{
    uint8_t* manager = NULL;
    uint32_t count = 0, child = WeaponChild(item, weapon);
    if (SafeRead(game + WP_MANAGER, &manager, 8) || manager == NULL || SafeRead((uintptr_t)manager + g_catalogue.count, &count, 4)) return 0;
    for (uint32_t i = 0; i < count && i < g_catalogue.items; i++)
    {
        uint32_t mixId; /* an index entry: {record, mixId, itemId, ...} (ownership.c) */
        if (SafeRead((uintptr_t)manager + g_catalogue.index + (size_t)i * 24 + 4, &mixId, 4)) return 0;
        if (mixId == child) return 1;
    }
    return 0;
}

/* A vanilla item on a weapon; NULL fine, else why not. EquipCustomizationItem checks neither the weapon's slots nor
 * what it offers, and the pick is saved and sent to the other players, who would build a weapon with a part it has no
 * place for. So only the weapon's own default of the slot, or an item the catalogue has under the weapon in a slot
 * its record lets the player change. */
static const char* WpVanillaWhy(uintptr_t game, uint32_t weapon, uint32_t slot, uint32_t item)
{
    uint32_t record[(REG_SLOTS_AT + 40) / 4]; /* 10 default {slot, item} pairs, then the 10 slots the player may change */
    const uint8_t* at = WpRecord(weapon);
    if (at == NULL || SafeRead((uintptr_t)at, record, sizeof record)) return "the weapon has no customization record";
    int listed = 0;
    for (int k = 0; k < REG_DEFAULT_PAIRS; k++)
    {
        if (record[2 * k] == slot && record[2 * k + 1] == item) return NULL;
        listed |= record[REG_SLOTS_AT / 4 + k] == slot;
    }
    if (!listed) return "the player may not change that slot on this weapon";
    return WpCatalogued(game, weapon, item) ? NULL : "that item is not offered on this weapon";
}

/* A paint for an item with no customization record (a pack's or emplacement's card): one of the game's paints, or a
 * mod's weapon pattern, in the paint slot. NULL fine, else why not. */
static const char* WpPaintWhy(uintptr_t game, uint32_t slot, uint32_t item)
{
    if (slot != WP_PAINT_SLOT) return "an item with no customization record takes a paint only (slot 3)";
    for (int i = 0; i < g_attachmentCount; i++)
        if (g_attachments[i].id == item) return g_attachments[i].state != 1 ? "that pattern is not in the game" : g_attachments[i].slot == WP_PAINT_SLOT ? NULL : "that attachment is not a paint";
    const uint8_t* vanilla = AttVanillaItem(game, item);
    return vanilla == NULL ? "no customization item has that id" : AttSlot(vanilla) == WP_PAINT_SLOT ? NULL : "that item is not a paint";
}

/* The customization item `item` in slot `slot`, offered on `weapon`; NULL fine, else why not. */
static const char* WpItemWhy(uintptr_t game, uint32_t weapon, uint32_t slot, uint32_t item)
{
    if (WpRecord(weapon) == NULL) return WpPaintWhy(game, slot, item);
    for (int i = 0; i < g_attachmentCount; i++)
    {
        const Attachment* a = &g_attachments[i];
        if (a->id != item) continue;
        if (a->state != 1) return "that attachment is not in the game";
        if (a->slot != slot) return "that attachment is for another slot";
        for (uint32_t w = 0; w < a->weaponCount; w++) if (a->weapons[w] == weapon) return NULL;
        return "that attachment is not offered on this weapon";
    }
    const uint8_t* vanilla = AttVanillaItem(game, item);
    if (vanilla == NULL) return "no customization item has that id";
    return AttSlot(vanilla) == slot ? WpVanillaWhy(game, weapon, slot, item) : "that item is for another slot";
}

/* Why an item with no entry in the store gets none (NULL: it gets one, kind 3). A vanilla support weapon's hellpod gives
 * no pickup prompt once the weapon has an entry (seen in game), and an item with no loadout record is no item. */
static const char* WpNewEntryWhy(uint32_t weapon)
{
    uint32_t type = 0;
    int vanilla = 0;
    if (!WpLoadout(weapon, &type, &vanilla)) return "the game has no such item";
    return vanilla && type == WP_TYPE_SUPPORT ? "a vanilla support weapon takes no entry: its hellpod would give no pickup prompt" : NULL;
}

static int ApiSetItemPick(HfMod* mod, uint32_t weapon, uint32_t slot, uint32_t item)
{
    uintptr_t game = g_game;
    const char* why = NULL;
    uint32_t create = 0;
    if (game == 0 || g_wpEquip == NULL) why = "the game's customization manager is not the reviewed one, or not loaded yet";
    else if (slot == 0 || slot >= WP_SLOTS) why = "slots are 1 to 9";
    else if (WpEntry(game, weapon) == NULL && (why = WpNewEntryWhy(weapon)) == NULL) create = 1;
    if (why == NULL) why = WpItemWhy(game, weapon, slot, item);
    if (why == NULL)
    {
        AcquireSRWLockExclusive(&g_wpLock);
        if (g_wpQueued < WP_QUEUE) g_wpQueue[g_wpQueued++] = (WpRequest){mod, weapon, slot, item, create};
        else why = "too many picks wait for the game thread";
        ReleaseSRWLockExclusive(&g_wpLock);
    }
    if (why != NULL) { ApiLog(mod, "set_item_pick(%08x, slot %u, %08x): %s", weapon, slot, item, why); return 1; }
    return 0;
}

/* A new entry of kind 3 for an item in the first free place (id 0), or NULL when the store is full. Game thread. */
static uint8_t* WpNewEntry(uintptr_t game, uint32_t weapon)
{
    uint8_t* manager = NULL;
    if (SafeRead(game + WP_MANAGER, &manager, 8) || manager == NULL) return NULL;
    uint8_t* store = manager + WP_STORE;
    for (uint32_t i = 0; i < WP_ENTRIES; i++)
    {
        uint8_t* entry = store + (size_t)i * WP_ENTRY;
        uint32_t id, kind = WP_KIND_OTHER;
        if (SafeRead((uintptr_t)entry, &id, 4)) return NULL;
        if (id != 0) continue;
        memset(entry, 0, WP_ENTRY);
        memcpy(entry + 4, &kind, 4);
        memcpy(entry, &weapon, 4);
        return entry;
    }
    return NULL;
}

/* Whether EquipCustomizationItem's bytes are the reviewed ones (once; logged when not). */
static void WpProve(uintptr_t game)
{
    static int proven;
    if (proven || game == 0) return;
    proven = 1;
    if (g_wpEquip == NULL && PinMatches(game + WP_EQUIP, kWpEquipPin, sizeof kWpEquipPin)) g_wpEquip = (WpEquipFn)(game + WP_EQUIP);
    else if (g_wpEquip == NULL) Note("item picks: the game's EquipCustomizationItem is not the reviewed one; set_item_pick is off");
}

/* On the game thread: the waiting picks, through the game's own call. */
static void ItemPicksTick(uintptr_t game)
{
    WpProve(game);
    WpRequest todo[WP_QUEUE];
    AcquireSRWLockExclusive(&g_wpLock);
    int n = g_wpQueued;
    memcpy(todo, g_wpQueue, sizeof todo);
    g_wpQueued = 0;
    ReleaseSRWLockExclusive(&g_wpLock);
    for (int i = 0; i < n; i++)
    {
        WpRequest* r = &todo[i];
        uint8_t* entry = WpEntry(game, r->weapon);
        if (entry == NULL && r->create) entry = WpNewEntry(game, r->weapon);
        if (entry == NULL || g_wpEquip == NULL)
        { ApiLog(r->mod, "set_item_pick(%08x, slot %u, %08x): dropped, the item's entry is gone or the store is full", r->weapon, r->slot, r->item); continue; }
        uint32_t t = WpTemplate(entry), shown;
        memcpy(&shown, entry + 8, 4);
        g_wpEquip(*(uint8_t**)(game + WP_MANAGER) + WP_STORE, r->weapon, r->item, r->slot, t, 1);
        ApiLog(r->mod, "set_item_pick: item %08x slot %u loads %08x (template %u%s%s)", r->weapon, r->slot, r->item, t + 1,
            shown < WP_TEMPLATES ? "" : "; it showed the game's defaults", r->create ? "; a new entry" : "");
    }
}
