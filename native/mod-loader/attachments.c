/* Weapon attachments of mods' own (SDK 17, add_attachment; docs/modding/content.md "Attachments of your own"). Included
 * by packages.c, whose game-thread update runs AttachmentsTick. game.dll (25480438; KB attachment-registration-static)
 * keeps items in g_settings (+0x37C5B50): up to 32 pointers to {items*, u32 count} blocks of 88-byte items, the count at
 * +0x348DA98 read on every call. A weapon's chosen item ids become keys (each item's add_path, +0x20) into the entity
 * deltas, [state + 0xF12E98], reloaded at every use. So an attachment is a copy of its base's item in HellForge's block,
 * appended to g_settings, and of its base's deltas under its own add_path in a grown copy of the delta storage, swapped
 * in; a unit of the mod's own replaces the base's where the deltas name it. Both are made again when the game reloads. */

/* Room for mods' attachments and weapon patterns together. Nothing in the game bounds it: the item lookups (0x11F46F0,
 * 0x11F4680) and a weapon's customization list (0x1370420) walk every item of every group, that list is a heap block
 * sized by them all (0x11F4760), a group's item count is a u32, the entity deltas' key map is HellForge's grown one
 * (key % slots, 0x5154C0), and a loadout names an attachment by its full 32-bit id, in co-op too (the loadout RPCs'
 * option arrays are 32-bit ints; a peer looks the id up in its own items). The customize screen's 64 cards a panel are
 * fixed (0x1493770), but they come from mastery package entries, which an attachment does not get. Each add_path also
 * needs its base's package in the game's package map, which held about 340 more: HellForge's copy of it grows
 * (patterns.c PatPackagesTick). */
#define ATT_MAX 1024
#define ATT_WEAPONS 16
#define ATT_TABLE 0x37C5B50u
#define ATT_COUNT 0x348DA98u
#define ATT_SLOTS 32u
#define ATT_DELTAS 0xF12E98u
#define ATT_ITEM 0x58u
#define ATT_ITEM_LOOKUP 0x11F46F0u
#define ATT_DELTA_LOOKUP 0x5154C0u
#define ATT_CUSTOMIZATION 271u
#define ATT_UNIT_CUSTOMIZATION 206u
#define PAT_MAX 128               /* unit patterns (patterns.c) */
/* The hash_lookup map from an add_path to the package loaded before its deltas apply (patterns.c PatPackagesTick): a
 * weapon loads a package for each of its attachments' add_paths there (0x139A3DE), and one with none loads nothing, so
 * a copy's unit and textures would be missing. Its readers, 0xFD25A0 and 0x12689C0, load the count before the entries. */
#define PAT_PACKAGE_LOOKUP 0xFD25A0u
#define PAT_PACKAGE_READER 0x1268A2Fu
#define PAT_PACKAGES 0x3799810u /* entries*; +8 u32 count (a power of 2); +0x10 u64 the empty key; +0x18 u32 the multiplier */
#define PAT_COLLECTION_SLOTS 12u  /* the game's unit skin collections */
_Static_assert(ATT_MAX * 3 + PAT_MAX <= REG_ATTACHMENT_TEXTS, "each attachment's three texts and each unit pattern's one have room (registry.c g_texts)");

static const uint8_t kAttItemPin[24] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x7c, 0x24, 0x10, 0x8b, 0x3d, 0x98, 0x93, 0x29, 0x02,
    0x45, 0x33, 0xd2, 0x85, 0xff, 0x74, 0x3b, 0x4c};
static const uint8_t kPatPackagePin[29] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x89, 0x7c, 0x24, 0x10, 0x44, 0x8b, 0x05, 0x67, 0x72, 0x7c,
    0x02, 0x33, 0xd2, 0x44, 0x8b, 0x15, 0x6e, 0x72, 0x7c, 0x02, 0x4c, 0x8b, 0xc9};
static const uint8_t kPatReaderPin[30] = {0x44, 0x8b, 0x05, 0xe2, 0x0d, 0x53, 0x02, 0x44, 0x8b, 0x15, 0xeb, 0x0d, 0x53, 0x02, 0x4d, 0x0f,
    0xaf, 0xd1, 0x41, 0x8d, 0x70, 0xff, 0x45, 0x85, 0xc0, 0x74, 0x42, 0x4c, 0x8b, 0x1d};
static const uint8_t kAttDeltaPin[30] = {0x48, 0x89, 0x5c, 0x24, 0x08, 0x48, 0x8b, 0x05, 0xcc, 0x6a, 0xf5, 0x02, 0x33, 0xd2, 0x45, 0x33,
    0xc0, 0x4c, 0x8b, 0xd9, 0x48, 0x8b, 0x98, 0x98, 0x2e, 0xf1, 0x00, 0x48, 0x8b, 0xc1};

/* A value an attachment's deltas write (HfAttachment.set): a member of one of the weapon's records and its bytes. */
typedef struct AttWrite { uint32_t component, offset, size; uint8_t bytes[8]; } AttWrite;

/* One copy of a base's deltas under a new key: an attachment's, or a pattern's (patterns.c). The base's unit becomes
 * `unit` where the Customization delta names it; a pattern's textures take the place of the base's (PatternTexture). */
typedef struct DeltaCopy
{
    uint64_t baseKey, addPath, unit;
    uint32_t unitMember;                /* typed model member of the private attachment copy */
    uint64_t patternLut;                 /* every pattern_lut the base's material overrides set (0: the base's) */
    uint64_t swaps[HF_PATTERN_SWAPS][2]; /* {from, to} texture hashes */
    uint32_t swapCount;
    HfMod* log;                          /* the mod told the base's textures, once (a pattern's) */
    const char* name;
    int collection;                      /* a unit pattern's collection, -1 for a weapon's (patterns.c) */
    const AttWrite* writes;              /* an attachment's own values (writeCount of them) */
    uint32_t writeCount;
} DeltaCopy;

typedef struct Attachment
{
    HfMod* mod;
    char name[96];
    char title[64];         /* a weapon pattern's name_text, for content() */
    uint32_t id, base, slot;
    uint32_t text[3];
    uint32_t weapons[ATT_WEAPONS];
    uint32_t weaponCount;
    int state;              /* 0 waiting, 1 in the game, -1 refused (logged) */
    int pattern;            /* a weapon pattern (add_pattern, patterns.c): a paint, offered on vanilla weapons too */
    DeltaCopy copy;
    float colours[HF_PATTERN_COLOURS][3]; /* a pattern's own swatch (colourCount of them), else the base's */
    uint32_t colourCount;
    AttWrite writes[HF_ATTACHMENT_SETS];  /* copy.writes points here */
} Attachment;
static Attachment g_attachments[ATT_MAX];
static int g_attachmentCount;
static uint8_t g_attItems[ATT_MAX * ATT_ITEM];
static struct { uint8_t* items; uint32_t count; uint32_t pad; } g_attBlock = {g_attItems, 0, 0};
static uint8_t* g_attGrownFrom;   /* the game's delta storage the grown one copies */
static uint8_t* g_attGrown;       /* HellForge's, swapped in */
static uint8_t* g_attSeen;        /* the game's storage last made from (AttDeltasTick), grown or not */
static int g_attProven;           /* AttProven: 0 not checked yet, 1 the lookups as reviewed, -1 not */
/* The game's data the grown storage copied: {from, to, size} bytes of each data array (AttDeltasMirror). The first is
 * every byte at its own offset; the others an attachment's with added members, copied after (attachment_extras.c). */
#define ATT_SPANS 1024
typedef struct AttSpan { uint32_t from, to, size; } AttSpan;
static AttSpan g_attSpans[ATT_SPANS];
static uint32_t g_attSpanCount;
static ULONGLONG g_attMirrorAt;   /* AttDeltasMirror's next compare */

static uint32_t Thin(const char* text) { return (uint32_t)(Murmur64A(text, strlen(text)) >> 32); }

/* A vanilla item by id from the game's blocks (not HellForge's), or NULL. */
static const uint8_t* AttVanillaItem(uintptr_t game, uint32_t id)
{
    uint32_t count = *(volatile uint32_t*)(game + ATT_COUNT);
    for (uint32_t k = 0; k < count && k < ATT_SLOTS; k++)
    {
        const uint8_t* block = *(uint8_t* const*)(game + ATT_TABLE + 8u * k);
        if (block == NULL || block == (const uint8_t*)&g_attBlock) continue;
        const uint8_t* items = *(uint8_t* const*)block;
        uint32_t n = *(const uint32_t*)(block + 8);
        for (uint32_t i = 0; items != NULL && i < n; i++)
            if (*(const uint32_t*)(items + (size_t)i * ATT_ITEM + 8) == id) return items + (size_t)i * ATT_ITEM;
    }
    return NULL;
}

static uint32_t AttSlot(const uint8_t* item)
{
    const uint32_t* slots = *(uint32_t* const*)(item + 0x30);
    return slots != NULL && *(const uint32_t*)(item + 0x38) > 0 ? slots[0] : 0;
}

/* The settings entry {count, first} of a delta key, or NULL (0x5154C0's search). */
static const uint32_t* AttDeltaSetting(const uint8_t* s, uint64_t key)
{
    const uint8_t* keys = *(uint8_t* const*)s;
    uint32_t slots = *(const uint32_t*)(s + 8);
    for (uint32_t probe = 0, at = slots ? (uint32_t)(key % slots) : 0; probe < slots; probe++, at = at + 1 == slots ? 0 : at + 1)
    {
        uint64_t k = *(const uint64_t*)(keys + 16u * at);
        if (k == key) return (const uint32_t*)(*(uint8_t* const*)(s + 0x10)) + 2u * *(const uint32_t*)(keys + 16u * at + 8);
        if (k == 0) break;
    }
    return NULL;
}

/* The storage's sizes, from what its keys reach: keys, settings, component settings, deltas and data bytes. Only the
 * named settings are followed: the game's rows after its last named one are not settings, and a delta named after them
 * (difficulty_countdown.c) would send their values past the end of the arrays. */
typedef struct AttSizes { uint32_t keys, settings, comps, deltas, data; } AttSizes;

/* One named settings entry's component settings, deltas and data, into *z (AttMeasure). */
static void AttMeasureSetting(const uint8_t* s, const uint32_t* from, AttSizes* z)
{
    const uint32_t* comps = *(uint32_t* const*)(s + 0x20);
    const uint32_t* deltas = *(uint32_t* const*)(s + 0x30);
    if (from[0] + from[1] > z->comps) z->comps = from[0] + from[1];
    for (uint32_t c = 0; c < from[0]; c++)
    {
        const uint32_t* comp = comps + 3u * (from[1] + c);
        if (comp[1] + comp[2] > z->deltas) z->deltas = comp[1] + comp[2];
        for (uint32_t d = 0; d < comp[2]; d++)
        {
            const uint32_t* delta = deltas + 3u * (comp[1] + d);
            if (delta[2] + delta[1] > z->data) z->data = delta[2] + delta[1];
        }
    }
}

static AttSizes AttMeasure(const uint8_t* s)
{
    AttSizes z = {0};
    const uint8_t* keys = *(uint8_t* const*)s;
    const uint32_t* settings = *(uint32_t* const*)(s + 0x10);
    for (uint32_t i = 0; i < *(const uint32_t*)(s + 8); i++)
    {
        if (!*(const uint64_t*)(keys + 16u * i)) continue;
        uint32_t index = *(const uint32_t*)(keys + 16u * i + 8);
        z.keys++;
        if (index + 1 > z.settings) z.settings = index + 1;
        AttMeasureSetting(s, settings + 2u * index, &z);
    }
    return z;
}

static void PatternTextures(const DeltaCopy* a, uint32_t component, uint32_t at, uint8_t* data, uint32_t size); /* patterns.c */

/* HfAttachment.unit replaces one physical Unit, not the customization item's lookup key. */
static uint32_t AttUnitOffset(uint32_t slot)
{
    switch (slot)
    {
        case 2: return offsetof(HfWeaponCustomization, optics_unit);
        case 4: return offsetof(HfWeaponCustomization, muzzle_unit);
        case 5: return offsetof(HfWeaponCustomization, magazine_unit);
        default: return UINT32_MAX;
    }
}

static int AttUnitDeltaOverlap(uint32_t at, uint32_t size, uint32_t field)
{
    return size != 0 && (at <= field ? field - at < size : at - field < sizeof(uint64_t));
}

static int AttUnitDeltaContains(uint32_t at, uint32_t size, uint32_t field)
{
    return at <= field && size >= sizeof(uint64_t) && field - at <= size - sizeof(uint64_t);
}

/* Partial or duplicate writes have no single model to substitute. */
static const char* AttUnitInDeltas(const uint32_t* comp, const uint32_t* deltas, const uint8_t* data, uint32_t field, int* found)
{
    for (uint32_t d = 0; d < comp[2]; d++)
    {
        const uint32_t* delta = deltas + 3u * (comp[1] + d);
        uint32_t at = delta[0], size = delta[1];
        if (!AttUnitDeltaOverlap(at, size, field)) continue;
        if (*found || !AttUnitDeltaContains(at, size, field))
            return "its base has ambiguous writes to the slot's model field";
        uint64_t physicalUnit = 0;
        memcpy(&physicalUnit, data + delta[2] + (field - at), sizeof physicalUnit);
        if (physicalUnit == 0) return "its base has no physical unit in the slot's model field";
        *found = 1;
    }
    return NULL;
}

/* Prove the base writes one complete physical Unit in the slot's typed member. */
static const char* AttResolveUnitMember(const uint8_t* s, const uint32_t* from, uint32_t field)
{
    const uint32_t* comps = *(uint32_t* const*)(s + 0x20);
    const uint32_t* deltas = *(uint32_t* const*)(s + 0x30);
    const uint8_t* data = *(uint8_t* const*)(s + 0x40);
    int found = 0;
    for (uint32_t c = 0; c < from[0]; c++)
    {
        const uint32_t* comp = comps + 3u * (from[1] + c);
        if (comp[0] != ATT_CUSTOMIZATION) continue;
        const char* why = AttUnitInDeltas(comp, deltas, data, field, &found);
        if (why != NULL) return why;
    }
    return found ? NULL : "its base has no writes to the slot's model field";
}

/* The arrays of a storage being made: its key map and slot count, settings, component settings, deltas and data. */
typedef struct AttArrays { uint8_t* keys; uint32_t slots; uint32_t *settings, *comps, *deltas; uint8_t* data; } AttArrays;

/* The base's delta of component c that holds all of w, or NULL: then w is a delta of its own after the base's. */
static const uint32_t* AttWriteCovered(const uint8_t* s, const uint32_t* setting, const AttWrite* w)
{
    const uint32_t* comps = *(uint32_t* const*)(s + 0x20);
    const uint32_t* deltas = *(uint32_t* const*)(s + 0x30);
    for (uint32_t c = 0; c < setting[0]; c++)
    {
        const uint32_t* comp = comps + 3u * (setting[1] + c);
        for (uint32_t d = 0; comp[0] == w->component && d < comp[2]; d++)
        {
            const uint32_t* delta = deltas + 3u * (comp[1] + d);
            if (w->offset >= delta[0] && w->offset + w->size <= delta[0] + delta[1]) return delta;
        }
    }
    return NULL;
}

/* Whether the base's setting has component c. */
static int AttHasComponent(const uint8_t* s, const uint32_t* setting, uint32_t c)
{
    const uint32_t* comps = *(uint32_t* const*)(s + 0x20);
    for (uint32_t i = 0; i < setting[0]; i++) if (comps[3u * (setting[1] + i)] == c) return 1;
    return 0;
}

/* Whether write i is the first of a.writes on its component (a component the base lacks gets one new setting). */
static int AttFirstOfComponent(const DeltaCopy* a, uint32_t i)
{
    for (uint32_t k = 0; k < i; k++) if (a->writes[k].component == a->writes[i].component) return 0;
    return 1;
}

/* a's writes of component c that the base's deltas do not hold, as deltas after *z's last: how many. */
static uint32_t AttWriteDeltas(const uint8_t* s, const uint32_t* setting, const DeltaCopy* a, uint32_t c, const AttArrays* to, AttSizes* z)
{
    uint32_t n = 0;
    for (uint32_t i = 0; i < a->writeCount; i++)
    {
        const AttWrite* w = &a->writes[i];
        if (w->component != c || AttWriteCovered(s, setting, w) != NULL) continue;
        uint32_t* nd = to->deltas + 3u * z->deltas++;
        nd[0] = w->offset; nd[1] = w->size; nd[2] = z->data;
        memcpy(to->data + z->data, w->bytes, w->size);
        z->data += w->size;
        n++;
    }
    return n;
}

/* a's writes the base's deltas hold, written over the copied bytes of component setting nc. */
static void AttWriteOver(const DeltaCopy* a, const uint32_t* nc, const AttArrays* to)
{
    for (uint32_t i = 0; i < a->writeCount; i++)
    {
        const AttWrite* w = &a->writes[i];
        for (uint32_t d = 0; w->component == nc[0] && d < nc[2]; d++)
        {
            const uint32_t* nd = to->deltas + 3u * (nc[1] + d);
            if (w->offset >= nd[0] && w->offset + w->size <= nd[0] + nd[1]) memcpy(to->data + nd[2] + (w->offset - nd[0]), w->bytes, w->size);
        }
    }
}

/* One component setting of s and its deltas and data, appended to `to` after *z's last: the new component setting. */
static uint32_t* AttCopyComponent(const uint8_t* s, const uint32_t* oc, const AttArrays* to, AttSizes* z)
{
    const uint32_t* oldDeltas = *(uint32_t* const*)(s + 0x30);
    const uint8_t* oldData = *(uint8_t* const*)(s + 0x40);
    uint32_t* nc = to->comps + 3u * z->comps++;
    nc[0] = oc[0]; nc[1] = z->deltas; nc[2] = oc[2];
    for (uint32_t d = 0; d < oc[2]; d++)
    {
        const uint32_t* od = oldDeltas + 3u * (oc[1] + d);
        uint32_t* nd = to->deltas + 3u * z->deltas++;
        nd[0] = od[0]; nd[1] = od[1]; nd[2] = z->data;
        memcpy(to->data + z->data, oldData + od[2], od[1]);
        z->data += od[1];
    }
    return nc;
}

/* The copied deltas of component setting nc: the base's unit replaced by the copy's where the Customization record
 * holds it, a pattern's textures swapped in. */
static void AttCopyFixups(const DeltaCopy* a, const uint32_t* nc, const AttArrays* to)
{
    for (uint32_t d = 0; d < nc[2]; d++)
    {
        const uint32_t* nd = to->deltas + 3u * (nc[1] + d);
        uint8_t* bytes = to->data + nd[2];
        if (a->unit && nc[0] == ATT_CUSTOMIZATION && AttUnitDeltaContains(nd[0], nd[1], a->unitMember))
            memcpy(bytes + (a->unitMember - nd[0]), &a->unit, sizeof a->unit);
        PatternTextures(a, nc[0], nd[0], bytes, nd[1]);
    }
}

/* a's writes to components the base's deltas lack, a component setting each after *z's last: how many settings. */
static uint32_t AttWriteComponents(const uint8_t* s, const uint32_t* from, const DeltaCopy* a, const AttArrays* to, AttSizes* z)
{
    uint32_t added = 0;
    for (uint32_t i = 0; i < a->writeCount; i++)
    {
        uint32_t component = a->writes[i].component;
        if (!AttFirstOfComponent(a, i) || AttHasComponent(s, from, component)) continue;
        uint32_t* nc = to->comps + 3u * z->comps++;
        nc[0] = component; nc[1] = z->deltas;
        nc[2] = AttWriteDeltas(s, from, a, component, to, z);
        added++;
    }
    return added;
}

/* One copy's deltas under its add_path: its settings entry, component settings, deltas and data appended; the base's
 * unit replaced by the copy's where the Customization record holds it, a pattern's textures swapped in. The copy's own
 * values go over the base's bytes that hold them; the others follow their component's deltas (the game copies a
 * setting's deltas in order), in a component setting of their own when the base has none. */
static void AttCopyDeltas(const uint8_t* s, const DeltaCopy* a, const AttArrays* to, AttSizes* z)
{
    const uint32_t* from = AttDeltaSetting(s, a->baseKey);
    const uint32_t* oldComps = *(uint32_t* const*)(s + 0x20);
    uint32_t first = z->comps, count = from[0];
    for (uint32_t c = 0; c < from[0]; c++)
    {
        uint32_t* nc = AttCopyComponent(s, oldComps + 3u * (from[1] + c), to, z);
        AttCopyFixups(a, nc, to);
        AttWriteOver(a, nc, to);
        int earlier = 0;
        for (uint32_t k = 0; k < c; k++) earlier |= oldComps[3u * (from[1] + k)] == nc[0];
        if (!earlier) nc[2] += AttWriteDeltas(s, from, a, nc[0], to, z);
    }
    count += AttWriteComponents(s, from, a, to, z);
    to->settings[2 * z->settings] = count;
    to->settings[2 * z->settings + 1] = first;
    z->settings++;
}

/* A key in the grown map: open addressing from key % slots, as 0x5154C0 searches. */
static void AttPut(uint8_t* keys, uint32_t slots, uint64_t key, uint32_t index)
{
    uint32_t at = (uint32_t)(key % slots);
    while (*(const uint64_t*)(keys + 16u * at) != 0) at = at + 1 == slots ? 0 : at + 1;
    memcpy(keys + 16u * at, &key, 8);
    memcpy(keys + 16u * at + 8, &index, 4);
}

/* What one copy adds: component settings, deltas and data bytes. */
static AttSizes AttExtra(const uint8_t* s, const DeltaCopy* a)
{
    AttSizes one = {0};
    const uint32_t* from = AttDeltaSetting(s, a->baseKey);
    const uint32_t* comps = *(uint32_t* const*)(s + 0x20);
    const uint32_t* deltas = *(uint32_t* const*)(s + 0x30);
    for (uint32_t c = 0; c < from[0]; c++)
    {
        const uint32_t* comp = comps + 3u * (from[1] + c);
        one.comps++;
        for (uint32_t d = 0; d < comp[2]; d++) { one.deltas++; one.data += deltas[3u * (comp[1] + d) + 1]; }
    }
    for (uint32_t i = 0; i < a->writeCount; i++)
    {
        if (AttWriteCovered(s, from, &a->writes[i]) == NULL) { one.deltas++; one.data += a->writes[i].size; }
        if (AttFirstOfComponent(a, i) && !AttHasComponent(s, from, a->writes[i].component)) one.comps++;
    }
    return one;
}

/* The grown storage's header: the game's 0x50 bytes with its own pointers and slot count; a word after a pointer that
 * equals the old count of that array takes the new count (what those words are is not known). */
static void AttHeader(uint8_t* g, const uint8_t* s, void* const* pointers, uint32_t slots, const AttSizes* old, const AttSizes* now)
{
    memcpy(g, s, 0x50);
    for (int p = 0; p < 5; p++) memcpy(g + 0x10 * p, &pointers[p], 8);
    memcpy(g + 8, &slots, 4);
    const uint32_t before[4] = {old->settings, old->comps, old->deltas, old->data}, after[4] = {now->settings, now->comps, now->deltas, now->data};
    for (int p = 1; p < 5; p++)
        if (*(const uint32_t*)(s + 0x10 * p + 8) == before[p - 1]) memcpy(g + 0x10 * p + 8, &after[p - 1], 4);
}

/* A span of the game's data copied to `to` (g_attSpans), joined to the last when it follows on from it. */
static void AttSpanAdd(uint32_t from, uint32_t to, uint32_t size)
{
    AttSpan* last = g_attSpanCount ? &g_attSpans[g_attSpanCount - 1] : NULL;
    if (last != NULL && last->from + last->size == from && last->to + last->size == to) { last->size += size; return; }
    static int full; /* logged once */
    if (g_attSpanCount == ATT_SPANS)
    {
        if (!full++) Note("attachments: more than %d copied delta spans; edits of the rest reach the game only from the next storage made", ATT_SPANS);
        return;
    }
    g_attSpans[g_attSpanCount++] = (AttSpan){from, to, size};
}

static AttSizes AttExtrasSize(const uint8_t* s); /* attachment_extras.c */
static void AttExtrasCopy(const uint8_t* s, const AttArrays* to, AttSizes* z);

/* A grown copy of the delta storage with these copies' deltas and the vanilla attachments' added members
 * (attachment_extras.c), in one VirtualAlloc block, or NULL. */
static uint8_t* AttGrow(const uint8_t* s, DeltaCopy* const* list, int n)
{
    AttSizes old = AttMeasure(s), add = AttExtrasSize(s), z;
    for (int i = 0; i < n; i++) { AttSizes one = AttExtra(s, list[i]); add.comps += one.comps; add.deltas += one.deltas; add.data += one.data; }
    uint32_t slots = 2 * (old.keys + (uint32_t)n) + 1;
    const size_t parts[5] = {16u * slots, 8u * (old.settings + (uint32_t)n + add.settings), 12u * (old.comps + add.comps), 12u * (old.deltas + add.deltas),
        (size_t)old.data + add.data};
    size_t at[5], size = 0x100;
    for (int p = 0; p < 5; p++) { at[p] = size; size += (parts[p] + 15) & ~(size_t)15; }
    uint8_t* g = (uint8_t*)VirtualAlloc(NULL, size, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE);
    if (g == NULL) return NULL;
    void* pointers[5];
    for (int p = 0; p < 5; p++) pointers[p] = g + at[p];
    memcpy(pointers[1], *(uint8_t* const*)(s + 0x10), 8u * old.settings);
    memcpy(pointers[2], *(uint8_t* const*)(s + 0x20), 12u * old.comps);
    memcpy(pointers[3], *(uint8_t* const*)(s + 0x30), 12u * old.deltas);
    memcpy(pointers[4], *(uint8_t* const*)(s + 0x40), old.data);
    g_attSpanCount = 0;
    AttSpanAdd(0, 0, old.data);
    const uint8_t* keys = *(uint8_t* const*)s;
    for (uint32_t i = 0; i < *(const uint32_t*)(s + 8); i++)
        if (*(const uint64_t*)(keys + 16u * i)) AttPut(pointers[0], slots, *(const uint64_t*)(keys + 16u * i), *(const uint32_t*)(keys + 16u * i + 8));
    z = old;
    const AttArrays to = {pointers[0], slots, pointers[1], pointers[2], pointers[3], pointers[4]};
    for (int i = 0; i < n; i++)
    {
        AttPut(to.keys, slots, list[i]->addPath, z.settings);
        AttCopyDeltas(s, list[i], &to, &z);
    }
    AttExtrasCopy(s, &to, &z);
    AttHeader(g, s, pointers, slots, &old, &z);
    return g;
}

/* The attachments' items in HellForge's block: each its base's 88 bytes (debug name, slot and colour lists stay the
 * game's, unless a pattern has a swatch of its own) with its own id, text and add_path. Returns how many. */
static uint32_t AttItems(uintptr_t game)
{
    uint32_t n = 0;
    for (int i = 0; i < g_attachmentCount; i++)
    {
        Attachment* a = &g_attachments[i];
        const uint8_t* base = a->state == 1 ? AttVanillaItem(game, a->base) : NULL;
        if (base == NULL) continue;
        uint8_t* row = g_attItems + (size_t)n++ * ATT_ITEM;
        memcpy(row, base, ATT_ITEM);
        memcpy(row + 8, &a->id, 4);
        if (a->text[0]) { memcpy(row + 0x0C, &a->text[1], 4); memcpy(row + 0x10, &a->text[0], 4); }
        if (a->text[2]) memcpy(row + 0x14, &a->text[2], 4);
        memcpy(row + 0x20, &a->copy.addPath, 8);
        if (a->colourCount)
        {
            const void* colours = a->colours;
            uint64_t count = a->colourCount;
            memcpy(row + 0x40, &colours, 8);
            memcpy(row + 0x48, &count, 8);
        }
    }
    return n;
}

/* Why an attachment cannot go in, or NULL; its base key and slot are set on the way. */
static const char* AttWhy(uintptr_t game, const uint8_t* s, Attachment* a)
{
    const uint8_t* base = AttVanillaItem(game, a->base);
    if (base == NULL) return "its base is not a customization item of the game";
    if (*(const uint64_t*)(base + 0x20) == 0) return "its base changes nothing (no add_path)";
    if (AttVanillaItem(game, a->id) != NULL) return "its id is a game item's";
    a->copy.baseKey = *(const uint64_t*)(base + 0x20);
    a->slot = AttSlot(base);
    if (a->pattern && a->slot != 3) return "its base is not a paint (the pattern slot)";
    if (AttDeltaSetting(s, a->copy.addPath) != NULL) return "its key is taken in the entity deltas";
    const uint32_t* from = AttDeltaSetting(s, a->copy.baseKey);
    if (from == NULL) return "its base has no entity deltas";
    if (a->copy.unit)
    {
        a->copy.unitMember = AttUnitOffset(a->slot);
        if (a->copy.unitMember == UINT32_MAX) return "a unit is for an optic, muzzle or magazine";
        return AttResolveUnitMember(s, from, a->copy.unitMember);
    }
    return NULL;
}

/* The waiting attachments that can go in, after the n ready already; the others refused (logged). Returns how many in
 * all, each with its state in states. */
static int AttResolve(uintptr_t game, const uint8_t* s, DeltaCopy** ready, int** states, int n)
{
    for (int i = 0; i < g_attachmentCount; i++)
    {
        Attachment* a = &g_attachments[i];
        if (a->state != 0) continue;
        const char* why = AttWhy(game, s, a);
        if (why != NULL) { a->state = -1; ApiLog(a->mod, "%s(%s): %s", a->pattern ? "add_pattern" : "add_attachment", a->name, why); continue; }
        states[n] = &a->state;
        ready[n++] = &a->copy;
    }
    return n;
}

/* Whether the game's item, delta and package lookups read as reviewed (once; logged when not). */
static int AttProven(uintptr_t game)
{
    if (!g_attProven)
    {
        g_attProven = PinMatches(game + ATT_ITEM_LOOKUP, kAttItemPin, sizeof kAttItemPin) && PinMatches(game + ATT_DELTA_LOOKUP, kAttDeltaPin, sizeof kAttDeltaPin) &&
            PinMatches(game + PAT_PACKAGE_LOOKUP, kPatPackagePin, sizeof kPatPackagePin) && PinMatches(game + PAT_PACKAGE_READER, kPatReaderPin, sizeof kPatReaderPin) ? 1 : -1;
        if (g_attProven < 0) Note("attachments: the game's item, delta or package lookup is not the reviewed one; no attachments or patterns");
    }
    return g_attProven > 0;
}

static int PatResolve(uintptr_t game, const uint8_t* s, DeltaCopy** ready, int** states, int n); /* patterns.c */
static int PatWaiting(uintptr_t game);                                                          /* patterns.c */
static void PatReset(void);                                                                      /* patterns.c */
static int g_attExtraCount;                                                                      /* attachment_extras.c */
static int g_patternCount;                                                                       /* patterns.c: unit skins */
static int AttExtrasPending(void), AttExtraWanted(const uint8_t* s, int i);
static void AttExtrasLive(void), AttExtrasUnmade(void);

/* The deltas made again from the game's storage: on a storage HellForge has not made from (a new load: every copy checked
 * again), when a pattern that waited for its table can go in now, or when an edit set or cleared a member added to a
 * vanilla attachment (attachment_extras.c). The ready ones' deltas are swapped in. */
/* The storage made from s with the attachments, patterns and added members that can go in, swapped in; again: one made
 * before is made again (a member cleared: without it). */
static void AttMakeDeltas(uintptr_t game, uint8_t* state, uint8_t* s, int again)
{
    for (int i = 0; i < g_attachmentCount; i++) if (g_attachments[i].state == 1) g_attachments[i].state = 0;
    PatReset();
    static DeltaCopy* ready[ATT_MAX + PAT_MAX * PAT_COLLECTION_SLOTS]; /* the game thread's only */
    static int* states[ATT_MAX + PAT_MAX * PAT_COLLECTION_SLOTS];
    int n = AttResolve(game, s, ready, states, 0);
    n = PatResolve(game, s, ready, states, n);
    int extras = 0;
    for (int i = 0; i < g_attExtraCount; i++) extras |= AttExtraWanted(s, i);
    uint8_t* grown = n || extras || again ? AttGrow(s, ready, n) : NULL;
    for (int i = 0; i < n; i++) { *states[i] = grown ? 1 : -1; ready[i]->log = NULL; } /* a pattern's textures are told once */
    if (g_attachmentCount || g_patternCount) WriteRegisteredItems(); /* the refused are not for the backend */
    if (grown == NULL) { AttExtrasUnmade(); return; }
    g_attGrownFrom = s;
    g_attGrown = grown; /* the old storage stays: a reader may hold it */
    SetStatePointer(state, ATT_DELTAS, grown);
    Note("attachments: %d attachment(s) and pattern(s) added to the entity deltas%s", n, extras ? ", with members added to vanilla attachments" : "");
}

/* Whether every named row of the storage reads within bounds, as DeltaReach (difficulty_countdown.c) checks the table
 * with every read guarded: AttMeasure and AttExtra then read it unguarded. */
static int AttReadable(const uint8_t* s)
{
    DeltaTable t = {0};
    t.table = (uintptr_t)s;
    if (SafeRead(t.table, t.arrays, sizeof t.arrays) || t.arrays[1] == 0 || t.arrays[1] > 0x100000) return 0;
    t.slots = (uint32_t)t.arrays[1];
    return DeltaReach(&t);
}

static void AttDeltasTick(uintptr_t game, uint8_t* state, uint8_t* s)
{
    static const uint8_t* unreadable; /* logged once a storage */
    static ULONGLONG retryAt;
    int again = s == g_attGrown && (PatWaiting(game) || AttExtrasPending());
    if (!again && (s == g_attGrown || (s == g_attSeen && !AttExtrasPending()))) return;
    /* A storage with a named row past what can be read is left as it is and read again a second later (#574). */
    if (!again && s == unreadable && GetTickCount64() < retryAt) return;
    if (!again && !AttReadable(s))
    {
        if (s != unreadable) Note("attachments: a named row of the entity deltas (0x%llx) is unreadable; nothing added until it reads", (unsigned long long)(uintptr_t)s);
        unreadable = s;
        retryAt = GetTickCount64() + 1000;
        return;
    }
    unreadable = NULL;
    g_attSeen = again ? g_attGrownFrom : s; /* again: from the game's own, which the grown one copies */
    AttMakeDeltas(game, state, g_attSeen, again);
}

/* Whether the attachment step is done with the entity delta table at `table`, so the level's countdown
 * (difficulty_countdown.c) may change it: the attachments' grown copy, or the game's storage they last made from; or
 * there is no attachment step to wait for (nothing added, no game-thread update, the lookups not the reviewed ones). The
 * step waits for the game's items, the countdown only for the table: when the countdown changed the game's table first,
 * the attachment step then read past the end of its arrays (#574). */
static int AttDeltasSettled(uintptr_t table)
{
    if ((g_attachmentCount == 0 && g_patternCount == 0 && g_attExtraCount == 0) || g_tickState < 0 || g_attProven < 0) return 1;
    return table != 0 && ((uint8_t*)table == g_attGrown || (uint8_t*)table == g_attSeen);
}

static int AttDeltaIsCopy(uintptr_t table) { return table != 0 && (uint8_t*)table == g_attGrown; }

/* The game's deltas edited after the grown storage copied them, copied again (#582). Edits of an entity delta (the stats
 * pass, set_stat, the editor: stats-tables.c StatsDeltaRow) write the game's storage: every reader of the field keeps its
 * address there, and a storage made again copies them. But the game reads the grown one, so each span it copied is
 * compared with the game's 4 times a second (the first is the whole data) and copied where an edit changed it; a weapon
 * takes its deltas when it is next built. The grown data is found through its pointer each time: the level's countdown
 * (difficulty_countdown.c) moves it to a read-only copy, at the same offsets. On the game thread, with the grown storage
 * swapped in. */
static void AttDeltasMirror(void)
{
    ULONGLONG now = GetTickCount64();
    if (now < g_attMirrorAt) return;
    g_attMirrorAt = now + 250;
    const uint8_t* from = *(uint8_t* const*)(g_attGrownFrom + 0x40);
    uint8_t* to = *(uint8_t* const*)(g_attGrown + 0x40);
    for (uint32_t i = 0; i < g_attSpanCount; i++)
    {
        const AttSpan* p = &g_attSpans[i];
        for (uint32_t at = 0; at < p->size; at += 64)
        {
            uint32_t n = p->size - at < 64 ? p->size - at : 64;
            if (memcmp(from + p->from + at, to + p->to + at, n)) ApiWrite((uintptr_t)(to + p->to + at), from + p->from + at, n);
        }
    }
}

/* HellForge's item block appended to g_settings when it is not there (the first time, or after the game's reload). */
static void AttItemsTick(uintptr_t game, uint32_t count)
{
    for (uint32_t k = 0; k < count; k++) if (*(uint8_t* const*)(game + ATT_TABLE + 8u * k) == (uint8_t*)&g_attBlock) return;
    g_attBlock.count = AttItems(game);
    if (g_attBlock.count == 0) return;
    *(uint8_t**)(game + ATT_TABLE + 8u * count) = (uint8_t*)&g_attBlock;
    MemoryBarrier(); /* the block is in its slot before the count shows it */
    *(volatile uint32_t*)(game + ATT_COUNT) = count + 1;
}

static int g_patternCount;                /* patterns.c: unit skins */
static void PatternsTick(uintptr_t game); /* patterns.c */
static void ItemPicksTick(uintptr_t game); /* item_picks.c */

/* On the game thread, once the game has its items and entity deltas. */
static void AttachmentsTick(void)
{
    uintptr_t game = g_game;
    if (game != 0) ItemPicksTick(game);
    if ((g_attachmentCount == 0 && g_patternCount == 0 && g_attExtraCount == 0) || game == 0 || !AttProven(game)) return;
    uint8_t* state = EntityState();
    uint8_t* s = StatePointer(state, ATT_DELTAS);
    uint32_t count = *(volatile uint32_t*)(game + ATT_COUNT);
    if (s == NULL || count == 0 || count >= ATT_SLOTS) return;
    AttDeltasTick(game, state, s);
    if (g_attGrown != NULL && StatePointer(state, ATT_DELTAS) == g_attGrown) AttDeltasMirror();
    AttExtrasLive();
    AttItemsTick(game, count);
    PatternsTick(game);
}

/* Its weapons: loadout ids add_weapon accepted. 1 if refused (logged). */
static int AttWeapons(HfMod* mod, const HfAttachment* def, Attachment* a)
{
    if (def->weapons == NULL || def->weapon_count == 0 || def->weapon_count > ATT_WEAPONS)
    { ApiLog(mod, "add_attachment(%s): it needs 1 to %d weapons", a->name, ATT_WEAPONS); return 1; }
    for (uint32_t i = 0; i < def->weapon_count; i++)
    {
        int found = 0;
        for (int w = 0; w < g_weaponCount && !found; w++) found = g_weapons[w].id == def->weapons[i] && !g_weapons[w].plain;
        if (!found) { ApiLog(mod, "add_attachment(%s): weapon %08x is not one add_weapon added", a->name, def->weapons[i]); return 1; }
        a->weapons[a->weaponCount++] = def->weapons[i];
    }
    return 0;
}

static int PatTaken(HfMod* mod, uint32_t id, uint64_t addPath, const char* name); /* patterns.c */

/* 1 (logged) when another attachment or pattern has its id or add_path. */
static int AttTaken(HfMod* mod, const Attachment* a)
{
    for (int i = 0; i < g_attachmentCount; i++)
        if (g_attachments[i].id == a->id || g_attachments[i].copy.addPath == a->copy.addPath)
        { ApiLog(mod, "%s(%s): its id or unit is %s's already", a->pattern ? "add_pattern" : "add_attachment", a->name, g_attachments[i].name); return 1; }
    return PatTaken(mod, a->id, a->copy.addPath, a->name);
}

/* Its own text ids: name, its upper-case copy and description, those the mod gives. */
static void AttText(const char* nameText, const char* description, const char* key, Attachment* a)
{
    if (nameText != NULL && nameText[0])
    {
        char upper[192];
        UpperCopy(nameText, upper, sizeof upper);
        a->text[0] = AddText(nameText, key, 0x11);
        a->text[1] = AddText(upper, key, 0x12);
    }
    if (description != NULL && description[0]) a->text[2] = AddText(description, key, 0x13);
}

/* An attachment (or a weapon pattern) taken in: its id, or 0 refused (logged). */
static uint32_t AttAdd(HfMod* mod, Attachment* a, const char* nameText, const char* description, const char* key)
{
    if (a->id == 0 || AttTaken(mod, a)) return 0;
    AttText(nameText, description, key, a);
    snprintf(a->title, sizeof a->title, "%s", nameText ? nameText : "");
    Attachment* slot = &g_attachments[g_attachmentCount];
    *slot = *a;
    slot->copy.name = slot->name;
    slot->copy.writes = slot->writes;
    MemoryBarrier();
    g_attachmentCount++;
    WriteRegisteredItems();
    return a->id;
}

static int AttachmentSets(HfMod* mod, const char* what, const HfSet* set, AttWrite* out, uint32_t* count); /* fields.c */

/* The SDK 17 HfAttachment ended before `set`: a mod built then passes that size. */
#define ATT_SDK17_SIZE offsetof(HfAttachment, set)

static uint32_t ApiAddAttachment(HfMod* mod, const HfAttachment* def)
{
    if (mod == NULL || def == NULL || def->size < ATT_SDK17_SIZE) { ApiLog(mod, "add_attachment: no attachment, or its size is not set (HfAttachment a = {sizeof a})"); return 0; }
    if (def->name == NULL || def->name[0] == 0 || strlen(def->name) >= sizeof g_attachments[0].name) { ApiLog(mod, "add_attachment: it needs a name (under 96 bytes)"); return 0; }
    if (g_fired[HF_EVENT_ENTITIES_READY]) { ApiLog(mod, "add_attachment(%s): too late; call it from hellforge_mod_init", def->name); return 0; }
    if (g_attachmentCount == ATT_MAX) { ApiLog(mod, "add_attachment(%s): mods added %d attachments and weapon patterns already", def->name, ATT_MAX); return 0; }
    Attachment a = {0};
    a.mod = mod;
    a.base = def->base;
    a.id = Thin(def->name);
    a.copy.unit = def->unit;
    a.copy.collection = -1;
    snprintf(a.name, sizeof a.name, "%s", def->name);
    char key[160];
    snprintf(key, sizeof key, "hellforge/attachment/%s", def->name);
    a.copy.addPath = def->unit ? def->unit : Murmur64A(key, strlen(key));
    const HfSet* set = def->size >= sizeof(HfAttachment) ? def->set : NULL;
    char what[128];
    snprintf(what, sizeof what, "add_attachment(%s)", a.name);
    if (AttachmentSets(mod, what, set, a.writes, &a.copy.writeCount)) return 0;
    if (a.id == 0 || AttWeapons(mod, def, &a) || AttAdd(mod, &a, def->name_text, def->description, key) == 0) return 0;
    ApiLog(mod, "adding attachment %s (item %08x) as a copy of item %08x on %u weapon(s), %u value(s) of its own", a.name, a.id, a.base,
        a.weaponCount, a.copy.writeCount);
    return a.id;
}

/* content() (fields.c) after the other kinds: the weapon patterns, for a mod's own picker. */
static int PatternContent(uint32_t* index, uint32_t size, HfContent* c)
{
    for (int i = 0; i < g_attachmentCount; i++)
    {
        const Attachment* a = &g_attachments[i];
        if (!a->pattern || a->state < 0 || (*index)-- != 0) continue;
        *c = (HfContent){size, HF_KIND_WEAPON_PATTERN, a->id, a->base, 0, a->mod->id, a->mod->folder, a->name, a->title[0] ? a->title : NULL};
        c->colours = a->colourCount ? (const float (*)[3])a->colours : NULL;
        c->colour_count = a->colourCount;
        return 1;
    }
    return 0;
}

/* The attachments for the backend (RegisteredItems.cs): {"mixId", "copyOf", "mod", "weapons"}, the refused left out (weapon
 * patterns are PatternItems'). */
static int AttachmentItems(char* text, int n, int size)
{
    n += snprintf(text + n, size - n, ",\"attachments\":[");
    int listed = 0;
    for (int i = 0; i < g_attachmentCount && n < size - REG_ITEM_ROOM; i++)
    {
        const Attachment* a = &g_attachments[i];
        if (a->state < 0 || a->pattern) continue;
        char mod[6 * 80 + 1];
        n += snprintf(text + n, size - n, "%s{\"mixId\":%u,\"copyOf\":%u,\"mod\":\"%s\",\"weapons\":[", listed++ ? "," : "", a->id, a->base,
            JsonText(a->mod->id, mod, sizeof mod));
        for (uint32_t w = 0; w < a->weaponCount; w++) n += snprintf(text + n, size - n, "%s%u", w ? "," : "", a->weapons[w]);
        n += snprintf(text + n, size - n, "]}");
    }
    return n + snprintf(text + n, size - n, "]");
}

#include "attachment_extras.c" /* members added to vanilla attachments' deltas (stats edits) */
#include "item_picks.c" /* SDK 23: an item's customization picks, set through the game's own call */
#include "patterns.c" /* mods' patterns: weapon paints (as attachments) and unit skins */
