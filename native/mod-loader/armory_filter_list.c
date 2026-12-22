/* SPDX-License-Identifier: GPL-3.0-only
 * Only the cards the game actually appended can reach the button. ArmoryFill keeps original
 * loadout records first and appends copies. The visible order can differ from either table. */
typedef struct AfCard
{
    uint32_t id, group;
    uint8_t flag0, flag1;
} AfCard;

typedef struct AfList
{
    AfCard cards[HF_ARMORY_MAX_ROWS];
    uint32_t count;
    uint64_t entities[HF_ARMORY_MAX_ROWS];
    uint32_t groups[HF_ARMORY_MAX_ROWS];
} AfList;

static uint32_t AfSlot(uint32_t type)
{
    switch (type)
    {
        case 1: return HF_ARMORY_SLOT_PRIMARY;
        case 3: return HF_ARMORY_SLOT_SECONDARY;
        case 4: return HF_ARMORY_SLOT_THROWABLE;
        default: return 0;
    }
}

/* Cross-check both keys against the current component 29 index. A missing mod entry never
 * turns an appended record into an original, including during a live replacement. */
static int AfIdentify(const uint8_t* entry, uint32_t type, HfArmoryListRow* row)
{
    uint32_t kind, record, id;
    uint64_t entity;
    memcpy(&id, entry, 4);
    memcpy(&entity, entry + 8, 8);
    memcpy(&kind, entry + 16, 4);
    if (!id || !entity || kind != type) return 0;
    const uint32_t slots = SlotsOf(REG_LOADOUT);
    const uint8_t* index = FindRow(g_loadoutTable, slots, 16, entity);
    if (!index) return 0;
    memcpy(&record, index + 8, 4);
    if (record >= g_loadoutRecords) return 0;
    const uint8_t* source = g_loadoutTable + (size_t)slots * 16 + (size_t)record * REG_LOADOUT_STRIDE;
    if (memcmp(source, &id, 4) || memcmp(source + 4, &kind, 4)) return 0;
    *row = (HfArmoryListRow){entity, id, AfSlot(type), record < REG_LOADOUT_RECORDS};
    return 1;
}

static const uint8_t* AfEntry(uint32_t first, uint32_t count, uint32_t id)
{
    const uint8_t* found = NULL;
    for (uint32_t k = 0; k < count; ++k)
    {
        const uint8_t* entry = g_armory + (size_t)(first + k) * 32;
        if (memcmp(entry, &id, 4)) continue;
        if (found) return NULL;
        found = entry;
    }
    return found;
}

static int AfRows(const AfList* list, uint32_t type, HfArmoryListRow* rows)
{
    if (!AfSlot(type) || !g_armory || !g_loadoutTable || !list->count || list->count > HF_ARMORY_MAX_ROWS) return 0;
    uint32_t first, count;
    memcpy(&first, g_armory + 0x1B24 + 4 * type, 4);
    memcpy(&count, g_armory + 0x1B40 + 4 * type, 4);
    if (first < REG_ARMORY_FIRST || (uint64_t)first + count > REG_ARMORY_FIRST + g_loadoutRecords ||
        g_loadoutRecords > REG_LOADOUT_RECORDS + RegRoom()) return 0;
    for (uint32_t i = 0; i < list->count; ++i)
    {
        const uint32_t id = list->cards[i].id;
        const uint8_t* found = AfEntry(first, count, id);
        if (!found || !AfIdentify(found, type, &rows[i])) return 0;
        for (uint32_t k = 0; k < i; ++k)
            if (rows[k].loadout_id == id || rows[k].entity == rows[i].entity) return 0;
    }
    return 1;
}

static int AfRelevant(const HfArmoryProjection* view, const ArmoryRegistration* record)
{
    for (uint32_t j = 0; j < view->row_count; ++j)
        if (view->rows[j].loadout_id == record->id || view->rows[j].entity == record->entity) return 1;
    return 0;
}

static int AfCopies(HfArmoryProjection* view, HfContent* copies)
{
    AcquireSRWLockShared(&g_armoryRegistryLock);
    int ok = g_armoryRegistryHasModded;
    for (int i = 0; ok && i < g_armoryRegistryCount; ++i)
    {
        const ArmoryRegistration* record = &g_armoryRegistry[i];
        if (!AfRelevant(view, record)) continue;
        if (!record->group || view->copy_count == HF_ARMORY_MAX_COPIES) { ok = 0; break; }
        /* The projector needs owner presence, not a pointer to a mod that may be removed. */
        copies[view->copy_count++] = (HfContent){.size = sizeof *copies, .kind = HF_KIND_ITEM, .id = record->id,
            .mod = "registered", .entity = record->entity, .armory_group = record->group};
    }
    ReleaseSRWLockShared(&g_armoryRegistryLock);
    return ok;
}

/* Game thread only. The SDK resolves every row before returning the Modded subset. Its
 * complement is Vanilla, including backports. Recheck the whole snapshot before a click. */
static int AfClassify(AfList* list, uint32_t type, int verify)
{
    static HfArmoryListRow rows[HF_ARMORY_MAX_ROWS];
    static HfContent copies[HF_ARMORY_MAX_COPIES];
    if (!AfRows(list, type, rows)) return 0;
    HfArmoryProjection view = {sizeof view, AfSlot(type), HF_ARMORY_VIEW_MODDED, list->count, rows, copies, 0};
    if (!AfCopies(&view, copies)) return 0;
    uint32_t indices[HF_ARMORY_MAX_ROWS], count, next = 0;
    if (ApiArmoryProject(&view, indices, HF_ARMORY_MAX_ROWS, &count) != HF_ARMORY_PROJECT_OK) return 0;
    for (uint32_t i = 0; i < list->count; ++i)
    {
        uint32_t group = HF_ARMORY_VIEW_VANILLA;
        if (next < count && indices[next] == i) { group = HF_ARMORY_VIEW_MODDED; next++; }
        if (verify && (list->entities[i] != rows[i].entity || list->groups[i] != group)) return 0;
        list->entities[i] = rows[i].entity;
        list->groups[i] = group;
    }
    return 1;
}

static uint32_t AfTarget(const AfList* list, uint32_t view, uint32_t focus)
{
    uint32_t first = 0;
    for (uint32_t i = 0; i < list->count; ++i)
    {
        if (view != HF_ARMORY_VIEW_ALL && list->groups[i] != view) continue;
        if (list->cards[i].id == focus) return focus;
        if (!first) first = list->cards[i].id;
    }
    return first;
}
