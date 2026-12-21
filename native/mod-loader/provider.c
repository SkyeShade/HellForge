/* Local mod settings shown by the editor. The game update runs callbacks; the UI reads only loader-owned data. */

#define PROVIDER_GROUPS 128u
#define PROVIDER_JOBS 64u

typedef struct ProviderEnum
{
    uint32_t index, count;
    HfProviderChoice choices[HF_PROVIDER_MAX_CHOICES];
} ProviderEnum;

typedef struct ProviderGroup
{
    HfProviderGroup view;
    HfProviderField* fields;
    ProviderEnum* enums;
    uint32_t enumCount;
    HfProviderLayoutMember* layout;
    uint32_t layoutCount;
    int32_t layoutOrder;
    HfMod* owner;
    HfProviderApply apply;
    void* user;
    int active, running, retiring;
} ProviderGroup;

typedef struct ProviderJob
{
    HfProviderReceipt receipt;
    HfMod* caller;
    uint32_t count;
    uint32_t fields[HF_PROVIDER_MAX_FIELDS];
    HfProviderEdit edits[HF_PROVIDER_MAX_FIELDS];
} ProviderJob;

static SRWLOCK g_providerLock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_providerIdle = CONDITION_VARIABLE_INIT;
static uint64_t g_providerGeneration, g_providerTicket;
static ProviderGroup g_providerGroups[PROVIDER_GROUPS];
static ProviderJob g_providerJobs[PROVIDER_JOBS];

static int ProviderText(const char* text, size_t bytes)
{
    return text[0] && memchr(text, 0, bytes) != NULL;
}

static int ProviderKeyChar(char c)
{
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.';
}

static int ProviderKey(const char* key)
{
    if (!ProviderText(key, HF_PROVIDER_KEY_BYTES)) return 0;
    for (; *key; key++) if (!ProviderKeyChar(*key)) return 0;
    return 1;
}

/* Mount sections use the catalogue's weapon names, including its literal " / " between name and slot. */
static int ProviderMountSection(const char* key)
{
    if (!ProviderKeyChar(*key)) return 0;
    for (; *key; key++) if (!ProviderKeyChar(*key) && !strchr(" /()", *key)) return 0;
    return ProviderKeyChar(key[-1]);
}

/* Exact catalogue sections include hierarchical keys such as att:magazine and mount:<weapon>. */
static int ProviderSectionKey(const char* key)
{
    if (!ProviderText(key, HF_PROVIDER_KEY_BYTES)) return 0;
    if (!strncmp(key, "mount:", 6)) return ProviderMountSection(key + 6);
    const char* segment = key;
    for (; *key; key++)
    {
        if (*key == ':' && key != segment) segment = key + 1;
        else if (!ProviderKeyChar(*key)) return 0;
    }
    return key != segment;
}

static int ProviderCompare(const HfProviderValue* a, const HfProviderValue* b)
{
    if (a->type == HF_PROVIDER_I64) return (a->data.i64 > b->data.i64) - (a->data.i64 < b->data.i64);
    if (a->type == HF_PROVIDER_F64) return (a->data.f64 > b->data.f64) - (a->data.f64 < b->data.f64);
    return (a->data.u64 > b->data.u64) - (a->data.u64 < b->data.u64);
}

static int ProviderPresent(uint32_t type, const HfProviderValue* v)
{
    if (v->flags != HF_PROVIDER_PRESENT || v->type != type) return 0;
    if (type == HF_PROVIDER_BOOL) return v->data.u64 <= 1;
    if (type == HF_PROVIDER_F64) return isfinite(v->data.f64);
    if (type == HF_PROVIDER_REF) return v->data.reference.kind != 0 &&
        ProviderText(v->data.reference.owner, sizeof v->data.reference.owner) &&
        ProviderText(v->data.reference.identity, sizeof v->data.reference.identity);
    return type >= HF_PROVIDER_I64 && type <= HF_PROVIDER_KEY;
}

static int ProviderWithin(const HfProviderField* f, const HfProviderValue* v)
{
    if (!ProviderPresent(f->type, v)) return 0;
    if (!(f->flags & HF_PROVIDER_BOUNDED)) return 1;
    return ProviderCompare(v, &f->minimum) >= 0 && ProviderCompare(v, &f->maximum) <= 0;
}

static int ProviderMetadata(const HfProviderField* f)
{
    const uint32_t allowed = HF_PROVIDER_EDITABLE | HF_PROVIDER_ALLOW_AUTO | HF_PROVIDER_BOUNDED;
    if (f->size != sizeof *f || (f->flags & ~allowed) || f->type < HF_PROVIDER_BOOL || f->type > HF_PROVIDER_REF ||
        !ProviderKey(f->key) || !ProviderText(f->title, sizeof f->title) || memchr(f->unit, 0, sizeof f->unit) == NULL) return 0;
    if ((f->flags & HF_PROVIDER_EDITABLE) && f->type > HF_PROVIDER_ENUM) return 0;
    if ((f->flags & HF_PROVIDER_BOUNDED) && f->type > HF_PROVIDER_F64) return 0;
    if (!(f->flags & HF_PROVIDER_BOUNDED)) return 1;
    return ProviderPresent(f->type, &f->minimum) && ProviderPresent(f->type, &f->maximum) &&
        ProviderCompare(&f->minimum, &f->maximum) <= 0;
}

static int ProviderConfigured(const HfProviderField* f, const HfProviderValue* v)
{
    if (v->type != f->type) return 0;
    if (v->flags == HF_PROVIDER_AUTO) return (f->flags & HF_PROVIDER_ALLOW_AUTO) != 0;
    return ProviderWithin(f, v);
}

static int ProviderInitial(const HfProviderField* f)
{
    return ProviderMetadata(f) &&
        (!f->step.flags || (f->type <= HF_PROVIDER_F64 && ProviderPresent(f->type, &f->step))) &&
        (!f->default_value.flags || ProviderWithin(f, &f->default_value)) &&
        (!f->configured.flags || ProviderConfigured(f, &f->configured)) &&
        (!f->effective.flags || ProviderPresent(f->type, &f->effective));
}

static int ProviderFields(const HfProviderDef* def)
{
    for (uint32_t i = 0; i < def->field_count; i++)
    {
        if (!ProviderInitial(&def->fields[i])) return 0;
        for (uint32_t j = 0; j < i; j++) if (!strcmp(def->fields[i].key, def->fields[j].key)) return 0;
    }
    return 1;
}

static int ProviderHasTarget(const HfProviderDef* def)
{
    return def->size >= offsetof(HfProviderDef, target_section) + sizeof def->target_section;
}

static int ProviderPageKind(uint32_t kind)
{
    return kind == HF_PROVIDER_TARGET_EDITOR_PAGE || kind == HF_PROVIDER_TARGET_EDITOR_CATEGORY;
}

static int ProviderCategoryValid(const HfProviderDef* def)
{
    if (def->size < offsetof(HfProviderDef, category_reserved) + sizeof def->category_reserved || def->category_reserved) return 0;
    switch (def->category_position)
    {
        case HF_PROVIDER_CATEGORY_FIRST: case HF_PROVIDER_CATEGORY_LAST: return !def->target_section[0];
        case HF_PROVIDER_CATEGORY_BEFORE: case HF_PROVIDER_CATEGORY_AFTER: return ProviderSectionKey(def->target_section);
        default: return 0;
    }
}

static int ProviderPageTargetValid(const HfProviderDef* def, int hasPage)
{
    if (!hasPage || def->target || !ProviderText(def->target_category, sizeof def->target_category) ||
        !ProviderText(def->target_page, sizeof def->target_page)) return 0;
    return def->target_kind == HF_PROVIDER_TARGET_EDITOR_CATEGORY ? ProviderCategoryValid(def) :
        (!def->target_section[0] || ProviderSectionKey(def->target_section));
}

static int ProviderTargetValid(const HfProviderDef* def)
{
    if (!ProviderHasTarget(def))
    {
        const size_t kindEnd = offsetof(HfProviderDef, target_kind) + sizeof def->target_kind;
        return def->size < kindEnd || def->target_kind != HF_PROVIDER_TARGET_EDITOR_CATEGORY;
    }
    if (def->target_reserved) return 0;
    const int hasPage = def->size >= offsetof(HfProviderDef, target_page) + sizeof def->target_page;
    if (ProviderPageKind(def->target_kind)) return ProviderPageTargetValid(def, hasPage);
    if (hasPage && (def->target_category[0] || def->target_page[0])) return 0;
    if (!def->target_kind) return !def->target && !def->target_section[0];
    return def->target_kind == HF_KIND_ENTITY && def->target &&
        (!def->target_section[0] || ProviderKey(def->target_section));
}

static const ProviderEnum* ProviderEnumOf(const ProviderEnum* sets, uint32_t count, uint32_t index)
{
    for (uint32_t i = 0; i < count; i++) if (sets[i].index == index) return &sets[i];
    return NULL;
}

static int ProviderEnumValue(const ProviderEnum* set, const HfProviderValue* value)
{
    if (set == NULL || value->flags != HF_PROVIDER_PRESENT) return 1;
    for (uint32_t i = 0; i < set->count; i++) if (set->choices[i].value == value->data.u64) return 1;
    return 0;
}

static int ProviderChoiceValid(const HfProviderChoice* choices, uint32_t index)
{
    const HfProviderChoice* c = &choices[index];
    if (c->size != sizeof *c || c->reserved || !ProviderText(c->title, sizeof c->title)) return 0;
    for (uint32_t i = 0; i < index; i++)
        if (choices[i].value == c->value || !strcmp(choices[i].title, c->title)) return 0;
    return 1;
}

static int ProviderEnumIndex(const HfProviderDef* def, const HfProviderEnumDef* e)
{
    if (e->size != sizeof *e || !ProviderKey(e->field) || e->choices == NULL ||
        !e->choice_count || e->choice_count > HF_PROVIDER_MAX_CHOICES) return -1;
    for (uint32_t i = 0; i < def->field_count; i++)
        if (def->fields[i].type == HF_PROVIDER_ENUM && !strcmp(def->fields[i].key, e->field)) return (int)i;
    return -1;
}

static int ProviderOwnEnum(const HfProviderDef* def, ProviderEnum* sets, uint32_t n)
{
    const HfProviderEnumDef* e = &def->enums[n];
    int index = ProviderEnumIndex(def, e);
    if (index < 0 || ProviderEnumOf(sets, n, (uint32_t)index)) return 0;
    for (uint32_t i = 0; i < e->choice_count; i++) if (!ProviderChoiceValid(e->choices, i)) return 0;
    ProviderEnum* set = &sets[n];
    set->index = (uint32_t)index;
    set->count = e->choice_count;
    memcpy(set->choices, e->choices, e->choice_count * sizeof *e->choices);
    const HfProviderField* f = &def->fields[index];
    return ProviderEnumValue(set, &f->configured) && ProviderEnumValue(set, &f->default_value) && ProviderEnumValue(set, &f->effective);
}

static int ProviderEnumCount(const HfProviderDef* def)
{
    if (def->size < offsetof(HfProviderDef, enums) + sizeof def->enums) return 0;
    if (def->enum_reserved || def->enum_count > HF_PROVIDER_MAX_ENUM_FIELDS ||
        (def->enum_count != 0 && def->enums == NULL)) return -1;
    return (int)def->enum_count;
}

static int ProviderEnumRequired(const HfProviderDef* def, const ProviderEnum* sets, uint32_t count)
{
    for (uint32_t i = 0; i < def->field_count; i++)
        if (def->fields[i].type == HF_PROVIDER_ENUM && (def->fields[i].flags & HF_PROVIDER_EDITABLE) &&
            !ProviderEnumOf(sets, count, i)) return 0;
    return 1;
}

/* Duplicate labels or values would make a selected option ambiguous. Copy only after checking the entire schema. */
static int ProviderEnums(const HfProviderDef* def, ProviderEnum** out)
{
    int count = ProviderEnumCount(def);
    if (count < 0 || (uint32_t)count > def->field_count) return -1;
    ProviderEnum* sets = count ? (ProviderEnum*)calloc((size_t)count, sizeof *sets) : NULL;
    if (count && !sets) return -1;
    for (int i = 0; i < count; i++) if (!ProviderOwnEnum(def, sets, (uint32_t)i)) { free(sets); return -1; }
    if (!ProviderEnumRequired(def, sets, (uint32_t)count)) { free(sets); return -1; }
    *out = sets;
    return count;
}

static int ProviderLayoutPlainKey(const char* key)
{
    for (; *key; key++) if ((unsigned char)*key < 32 || (unsigned char)*key >= 127) return 0;
    return 1;
}

static int ProviderLayoutFieldOnce(const HfProviderDef* def, const char* key, uint64_t* seen)
{
    if (!ProviderKey(key)) return 0;
    for (uint32_t i = 0; i < def->field_count; i++)
    {
        if (strcmp(def->fields[i].key, key)) continue;
        const uint64_t mask = UINT64_C(1) << i;
        if (*seen & mask) return 0;
        *seen |= mask;
        return 1;
    }
    return 0;
}

static int ProviderLayoutNativeOnce(const HfProviderLayoutMember* members, uint32_t index)
{
    const HfProviderLayoutMember* member = &members[index];
    if (!ProviderLayoutPlainKey(member->key)) return 0;
    for (uint32_t j = 0; j < index; j++)
        if (members[j].kind == member->kind && !strcmp(members[j].key, member->key)) return 0;
    return 1;
}

static int ProviderLayoutMemberValid(const HfProviderDef* def, const HfProviderLayoutDef* layout,
    uint32_t index, uint64_t* seen)
{
    const HfProviderLayoutMember* member = &layout->members[index];
    if (member->size != sizeof *member || !ProviderText(member->key, sizeof member->key)) return 0;
    if (member->kind == HF_PROVIDER_LAYOUT_NATIVE)
        return def->target_kind != HF_PROVIDER_TARGET_EDITOR_CATEGORY && ProviderLayoutNativeOnce(layout->members, index);
    return member->kind == HF_PROVIDER_LAYOUT_FIELD && ProviderLayoutFieldOnce(def, member->key, seen);
}

/* A layout changes only the presentation of fields already in this group and exact native references.
 * It grants no ability to write a referenced native field or to hide another provider's fields. */
static int ProviderLayoutCopy(const HfProviderDef* def, HfProviderLayoutMember** out)
{
    if (def->size < offsetof(HfProviderDef, layout) + sizeof def->layout || !def->layout) return 0;
    const HfProviderLayoutDef* layout = def->layout;
    if (layout->size < sizeof *layout || layout->reserved || !def->target_kind ||
        (!def->target_section[0] && !ProviderPageKind(def->target_kind)) ||
        layout->count < def->field_count || layout->count > HF_PROVIDER_LAYOUT_MAX_MEMBERS || !layout->members) return -1;
    uint64_t seen = 0;
    for (uint32_t i = 0; i < layout->count; i++)
        if (!ProviderLayoutMemberValid(def, layout, i, &seen)) return -1;
    if (seen != UINT64_MAX >> (64 - def->field_count)) return -1;
    *out = (HfProviderLayoutMember*)malloc(layout->count * sizeof **out);
    if (!*out) return -1;
    memcpy(*out, layout->members, layout->count * sizeof **out);
    return (int)layout->count;
}

static ProviderGroup* ProviderSlot(HfMod* mod, const char* key)
{
    ProviderGroup* freeSlot = NULL;
    for (size_t i = 0; i < PROVIDER_GROUPS; i++)
    {
        ProviderGroup* p = &g_providerGroups[i];
        if (p->owner == mod && !strcmp(p->view.key, key)) return NULL;
        if (p->owner == NULL && freeSlot == NULL) freeSlot = p;
    }
    return freeSlot;
}

static void ProviderInstall(ProviderGroup* p, HfMod* mod, const HfProviderDef* def, HfProviderField* copy)
{
    p->owner = mod;
    p->apply = def->apply;
    p->user = def->user;
    p->fields = copy;
    p->view = (HfProviderGroup){sizeof p->view, def->field_count, ++g_providerGeneration, 1};
    snprintf(p->view.owner, sizeof p->view.owner, "%s", mod->id);
    snprintf(p->view.key, sizeof p->view.key, "%s", def->key);
    snprintf(p->view.title, sizeof p->view.title, "%s", def->title);
    if (ProviderHasTarget(def))
    {
        p->view.target_kind = def->target_kind;
        p->view.target = def->target;
        snprintf(p->view.target_section, sizeof p->view.target_section, "%s", def->target_section);
        if (ProviderPageKind(def->target_kind))
        {
            snprintf(p->view.target_category, sizeof p->view.target_category, "%s", def->target_category);
            snprintf(p->view.target_page, sizeof p->view.target_page, "%s", def->target_page);
            if (def->target_kind == HF_PROVIDER_TARGET_EDITOR_CATEGORY) p->view.category_position = def->category_position;
        }
    }
}

static uint64_t ApiProviderRegister(HfMod* mod, const HfProviderDef* def)
{
    if (mod == NULL || g_callingMod != mod || (!g_modsSettingUp && !mod->staging) || ModGone(mod) || def == NULL || def->size < offsetof(HfProviderDef, target_kind) || def->apply == NULL ||
        !ProviderKey(def->key) || !ProviderText(def->title, sizeof def->title) ||
        def->field_count == 0 || def->field_count > HF_PROVIDER_MAX_FIELDS || def->fields == NULL || !ProviderTargetValid(def) || !ProviderFields(def)) return 0;
    size_t bytes = def->field_count * sizeof *def->fields;
    HfProviderField* copy = (HfProviderField*)malloc(bytes);
    if (copy == NULL) return 0;
    memcpy(copy, def->fields, bytes);
    ProviderEnum* sets = NULL;
    int enumCount = ProviderEnums(def, &sets);
    if (enumCount < 0) { free(copy); return 0; }
    HfProviderLayoutMember* layout = NULL;
    int layoutCount = ProviderLayoutCopy(def, &layout);
    if (layoutCount < 0) { free(copy); free(sets); return 0; }
    AcquireSRWLockExclusive(&g_providerLock);
    ProviderGroup* p = ProviderSlot(mod, def->key);
    uint64_t generation = 0;
    if (p != NULL)
    {
        ProviderInstall(p, mod, def, copy);
        p->enums = sets;
        p->enumCount = (uint32_t)enumCount;
        p->layout = layout;
        p->layoutCount = (uint32_t)layoutCount;
        if (layoutCount) p->layoutOrder = def->layout->order;
        generation = p->view.generation;
    }
    ReleaseSRWLockExclusive(&g_providerLock);
    if (generation == 0) { free(copy); free(sets); free(layout); }
    return generation;
}

/* A staged DLL must not accept settings during the live transaction or its load events. */
static void ProviderActivate(HfMod* mod)
{
    AcquireSRWLockExclusive(&g_providerLock);
    for (size_t i = 0; i < PROVIDER_GROUPS; i++)
        if (g_providerGroups[i].owner == mod) g_providerGroups[i].active = 1;
    ReleaseSRWLockExclusive(&g_providerLock);
}

static int ProviderReady(const ProviderGroup* p)
{
    return p->active && p->owner && p->owner->loaded && !p->owner->staging && !p->owner->removed && !ModGone(p->owner) &&
        !p->retiring && g_tickState == 1 && !g_modsSettingUp;
}

static int ProviderVisible(const ProviderGroup* p, const HfMod* mod)
{
    return mod != NULL && ProviderReady(p) && (p->owner == mod || !strcmp(mod->id, EDITOR_ID));
}

static ProviderGroup* ProviderGeneration(uint64_t generation)
{
    for (size_t i = 0; i < PROVIDER_GROUPS; i++)
        if (g_providerGroups[i].owner && g_providerGroups[i].view.generation == generation) return &g_providerGroups[i];
    return NULL;
}

static void ProviderCopyGroup(const ProviderGroup* p, HfProviderGroup* out)
{
    uint32_t bytes = out->size;
    if (bytes > sizeof p->view) bytes = sizeof p->view;
    memcpy(out, &p->view, bytes);
    out->size = bytes;
}

static int ApiProviderGroup(HfMod* mod, uint32_t index, HfProviderGroup* out)
{
    if (mod == NULL || ModGone(mod) || out == NULL || out->size < offsetof(HfProviderGroup, target_kind)) return 0;
    int found = 0;
    AcquireSRWLockExclusive(&g_providerLock);
    for (size_t i = 0; i < PROVIDER_GROUPS; i++)
        if (ProviderVisible(&g_providerGroups[i], mod) && index-- == 0) { ProviderCopyGroup(&g_providerGroups[i], out); found = 1; break; }
    ReleaseSRWLockExclusive(&g_providerLock);
    return found;
}

static int ApiProviderField(HfMod* mod, uint64_t generation, uint64_t revision, uint32_t index, HfProviderField* out)
{
    if (mod == NULL || ModGone(mod) || out == NULL || out->size < sizeof *out) return 0;
    AcquireSRWLockExclusive(&g_providerLock);
    ProviderGroup* p = ProviderGeneration(generation);
    int found = p != NULL && ProviderVisible(p, mod) && p->view.revision == revision && index < p->view.field_count;
    if (found) *out = p->fields[index];
    ReleaseSRWLockExclusive(&g_providerLock);
    return found;
}

static int ApiProviderLayout(HfMod* mod, uint64_t generation, uint64_t revision, HfProviderLayoutView* out,
    HfProviderLayoutMember* members, uint32_t capacity)
{
    if (!mod || ModGone(mod) || !out || out->size < sizeof *out || !members) return 0;
    AcquireSRWLockExclusive(&g_providerLock);
    const ProviderGroup* p = ProviderGeneration(generation);
    int found = p && ProviderVisible(p, mod) && p->view.revision == revision && p->layoutCount && capacity >= p->layoutCount;
    if (found)
    {
        *out = (HfProviderLayoutView){sizeof *out, p->layoutCount, generation, revision, p->layoutOrder, 0};
        memcpy(members, p->layout, p->layoutCount * sizeof *members);
    }
    ReleaseSRWLockExclusive(&g_providerLock);
    return found;
}

HF_MOD_EXPORT const HfProviderLayoutApiV1* hellforge_provider_layout_api_v2(void)
{
    static const HfProviderLayoutApiV1 api = {sizeof api, &g_api, ApiProviderLayout};
    return &api;
}

static int ProviderFieldIndex(const ProviderGroup* p, const char* key)
{
    if (!ProviderKey(key)) return -1;
    for (uint32_t i = 0; i < p->view.field_count; i++) if (!strcmp(p->fields[i].key, key)) return (int)i;
    return -1;
}

static const HfProviderChoice* ProviderChoiceAt(const ProviderGroup* p, const char* field, uint32_t index)
{
    int at = ProviderFieldIndex(p, field);
    const ProviderEnum* set = at >= 0 ? ProviderEnumOf(p->enums, p->enumCount, (uint32_t)at) : NULL;
    return set != NULL && index < set->count ? &set->choices[index] : NULL;
}

static int ApiProviderEnumChoice(HfMod* mod, uint64_t generation, uint64_t revision, const char* field, uint32_t index,
    HfProviderChoice* out)
{
    if (mod == NULL || ModGone(mod) || field == NULL || out == NULL || out->size < sizeof *out) return 0;
    AcquireSRWLockExclusive(&g_providerLock);
    const ProviderGroup* p = ProviderGeneration(generation);
    const HfProviderChoice* c = p != NULL && ProviderVisible(p, mod) && p->view.revision == revision
        ? ProviderChoiceAt(p, field, index) : NULL;
    int found = c != NULL;
    if (found) *out = *c;
    ReleaseSRWLockExclusive(&g_providerLock);
    return found;
}

static int ProviderEditValue(const ProviderGroup* p, uint32_t index, const HfProviderValue* value)
{
    const HfProviderField* f = &p->fields[index];
    return (f->flags & HF_PROVIDER_EDITABLE) && ProviderConfigured(f, value) &&
        ProviderEnumValue(ProviderEnumOf(p->enums, p->enumCount, index), value);
}

static int ProviderValidate(const ProviderGroup* p, const HfProviderBatch* batch, ProviderJob* job)
{
    uint64_t seen = 0;
    for (uint32_t i = 0; i < batch->count; i++)
    {
        const HfProviderEdit* e = &batch->edits[i];
        int index = ProviderFieldIndex(p, e->key);
        if (index < 0 || (seen & (UINT64_C(1) << index))) return 0;
        if (!ProviderEditValue(p, (uint32_t)index, &e->value)) return 0;
        seen |= UINT64_C(1) << index;
        job->fields[i] = (uint32_t)index;
    }
    return 1;
}

static int ProviderBusy(const ProviderJob* job)
{
    return job->receipt.status == HF_PROVIDER_QUEUED || job->receipt.status == HF_PROVIDER_RUNNING;
}

static ProviderJob* ProviderJobSlot(void)
{
    ProviderJob* oldest = NULL;
    for (size_t i = 0; i < PROVIDER_JOBS; i++)
    {
        ProviderJob* j = &g_providerJobs[i];
        if (!j->receipt.ticket) return j;
        if (!ProviderBusy(j) && (oldest == NULL || j->receipt.ticket < oldest->receipt.ticket)) oldest = j;
    }
    return oldest;
}

static int ProviderGroupBusy(uint64_t generation)
{
    for (size_t i = 0; i < PROVIDER_JOBS; i++)
        if (g_providerJobs[i].receipt.generation == generation && ProviderBusy(&g_providerJobs[i])) return 1;
    return 0;
}

static void ProviderReceipt(ProviderJob* job, uint32_t status, const char* reason)
{
    job->receipt.status = status;
    snprintf(job->receipt.reason, sizeof job->receipt.reason, "%s", reason);
}

static void ProviderPrepare(const ProviderGroup* p, const HfProviderBatch* batch, HfMod* mod, ProviderJob* job)
{
    job->receipt = (HfProviderReceipt){sizeof job->receipt, HF_PROVIDER_QUEUED, 0, 0, ++g_providerTicket,
        p->view.generation, p->view.revision};
    job->caller = mod;
    if (batch->revision != p->view.revision) { ProviderReceipt(job, HF_PROVIDER_STALE, "group revision changed"); return; }
    if (!ProviderValidate(p, batch, job)) { ProviderReceipt(job, HF_PROVIDER_REFUSED, "invalid, duplicate or read-only field"); return; }
    job->count = batch->count;
    memcpy(job->edits, batch->edits, batch->count * sizeof *batch->edits);
}

static uint64_t ApiProviderSubmit(HfMod* mod, const HfProviderBatch* batch)
{
    if (mod == NULL || ModGone(mod) || batch == NULL || batch->size < sizeof *batch || batch->edits == NULL ||
        batch->count == 0 || batch->count > HF_PROVIDER_MAX_FIELDS) return 0;
    AcquireSRWLockExclusive(&g_providerLock);
    ProviderGroup* p = ProviderGeneration(batch->generation);
    ProviderJob* j = p != NULL && ProviderVisible(p, mod) && !ProviderGroupBusy(batch->generation) ? ProviderJobSlot() : NULL;
    uint64_t ticket = 0;
    if (j != NULL) { ProviderPrepare(p, batch, mod, j); ticket = j->receipt.ticket; }
    ReleaseSRWLockExclusive(&g_providerLock);
    return ticket;
}

static int ApiProviderPoll(HfMod* mod, uint64_t ticket, HfProviderReceipt* out)
{
    if (mod == NULL || ModGone(mod) || out == NULL || out->size < sizeof *out || ticket == 0) return 0;
    int found = 0;
    AcquireSRWLockExclusive(&g_providerLock);
    for (size_t i = 0; i < PROVIDER_JOBS; i++)
    {
        ProviderJob* j = &g_providerJobs[i];
        if (j->caller == mod && j->receipt.ticket == ticket) { *out = j->receipt; found = 1; break; }
    }
    ReleaseSRWLockExclusive(&g_providerLock);
    return found;
}


static int ProviderObservedValue(const ProviderGroup* p, uint32_t index, const HfProviderValue* value)
{
    return ProviderPresent(p->fields[index].type, value) && ProviderEnumValue(ProviderEnumOf(p->enums, p->enumCount, index), value);
}

static int ProviderObservation(const ProviderGroup* p, uint32_t count, const HfProviderEdit* actual, uint32_t* fields)
{
    uint64_t seen = 0;
    for (uint32_t i = 0; i < count; i++)
    {
        int index = ProviderFieldIndex(p, actual[i].key);
        if (index < 0 || (seen & (UINT64_C(1) << index))) return 0;
        const HfProviderValue* value = &actual[i].value;
        if (value->flags && !ProviderObservedValue(p, (uint32_t)index, value)) return 0;
        seen |= UINT64_C(1) << index;
        fields[i] = (uint32_t)index;
    }
    return 1;
}

static int ApiProviderReport(HfMod* mod, uint64_t generation, uint64_t revision, uint32_t count, const HfProviderEdit* actual)
{
    if (mod == NULL || actual == NULL || count == 0 || count > HF_PROVIDER_MAX_FIELDS) return 0;
    uint32_t fields[HF_PROVIDER_MAX_FIELDS];
    AcquireSRWLockExclusive(&g_providerLock);
    ProviderGroup* p = ProviderGeneration(generation);
    int okay = p && p->owner == mod && ProviderReady(p) && !p->running && p->view.revision == revision &&
        ProviderObservation(p, count, actual, fields);
    if (okay) for (uint32_t i = 0; i < count; i++) p->fields[fields[i]].effective = actual[i].value;
    ReleaseSRWLockExclusive(&g_providerLock);
    return okay;
}

static ProviderJob* ProviderNext(void)
{
    ProviderJob* next = NULL;
    for (size_t i = 0; i < PROVIDER_JOBS; i++)
    {
        ProviderJob* j = &g_providerJobs[i];
        if (j->receipt.status == HF_PROVIDER_QUEUED && (next == NULL || j->receipt.ticket < next->receipt.ticket)) next = j;
    }
    return next;
}

static void ProviderPublish(ProviderGroup* p, ProviderJob* j, HfProviderResult* result)
{
    for (uint32_t i = 0; i < j->count; i++) p->fields[j->fields[i]].configured = j->edits[i].value;
    /* Dependent effective values may change too. The receipt is not a runtime readback. */
    for (uint32_t i = 0; i < p->view.field_count; i++) memset(&p->fields[i].effective, 0, sizeof p->fields[i].effective);
    j->receipt.revision = ++p->view.revision;
    if (result->effect <= HF_PROVIDER_EFFECT_NEXT_MISSION) j->receipt.effect = result->effect;
    if (result->persistence <= HF_PROVIDER_PERSIST_FAILED) j->receipt.persistence = result->persistence;
    ProviderReceipt(j, HF_PROVIDER_COMMITTED, result->reason);
}

static void ProviderRun(ProviderGroup* p, ProviderJob* j)
{
    p->running = 1;
    j->receipt.status = HF_PROVIDER_RUNNING;
    HfProviderBatch batch = {sizeof batch, j->count, p->view.generation, p->view.revision, j->edits};
    HfProviderResult result = {sizeof result};
    ReleaseSRWLockExclusive(&g_providerLock);
    HfMod* previous = g_callingMod;
    g_callingMod = p->owner;
    int accepted = p->apply(p->owner, &batch, &result, p->user);
    g_callingMod = previous;
    AcquireSRWLockExclusive(&g_providerLock);
    result.reason[sizeof result.reason - 1] = 0;
    if (!ProviderReady(p)) ProviderReceipt(j, HF_PROVIDER_STALE, "mod was taken out");
    else if (accepted == 1) ProviderPublish(p, j, &result);
    else ProviderReceipt(j, HF_PROVIDER_REFUSED, result.reason);
    p->running = 0;
    WakeAllConditionVariable(&g_providerIdle);
}

static void ProviderTick(void)
{
    AcquireSRWLockExclusive(&g_providerLock);
    ProviderJob* j = ProviderNext();
    if (j != NULL)
    {
        ProviderGroup* p = ProviderGeneration(j->receipt.generation);
        if (p == NULL || !ProviderReady(p) || !ProviderVisible(p, j->caller) || ModGone(j->caller) ||
            j->receipt.revision != p->view.revision) ProviderReceipt(j, HF_PROVIDER_STALE, "mod or revision changed");
        else ProviderRun(p, j);
    }
    ReleaseSRWLockExclusive(&g_providerLock);
}

static void ProviderCancel(const ProviderGroup* p, const HfMod* mod)
{
    for (size_t i = 0; i < PROVIDER_JOBS; i++)
    {
        ProviderJob* j = &g_providerJobs[i];
        if (j->receipt.status == HF_PROVIDER_QUEUED && (j->caller == mod || (p && j->receipt.generation == p->view.generation)))
            ProviderReceipt(j, HF_PROVIDER_STALE, "mod was taken out");
    }
}

/* No callback may access the mod's context once its unload function can run. */
static void ProviderRetire(HfMod* mod)
{
    AcquireSRWLockExclusive(&g_providerLock);
    ProviderCancel(NULL, mod);
    for (size_t i = 0; i < PROVIDER_JOBS; i++)
        if (g_providerJobs[i].caller == mod) g_providerJobs[i].caller = NULL;
    for (size_t i = 0; i < PROVIDER_GROUPS; i++)
        if (g_providerGroups[i].owner == mod)
        {
            g_providerGroups[i].retiring = 1;
            ProviderCancel(&g_providerGroups[i], mod);
        }
    for (size_t i = 0; i < PROVIDER_GROUPS; i++)
    {
        ProviderGroup* p = &g_providerGroups[i];
        if (p->owner != mod) continue;
        while (p->running) SleepConditionVariableSRW(&g_providerIdle, &g_providerLock, INFINITE, 0);
        free(p->fields);
        free(p->enums);
        free(p->layout);
        memset(p, 0, sizeof *p);
    }
    ReleaseSRWLockExclusive(&g_providerLock);
}

/* Boot registrations become available only after the mod accepts its own initialization. */
static int ProviderBootResult(HfMod* mod, int result)
{
    if (result == 0) ProviderActivate(mod);
    else ProviderRetire(mod);
    return result;
}

/* Divergent development loaders may append unrelated functions at the same HfApi offsets. */
HF_MOD_EXPORT const HfApi* hellforge_provider_api_v2(void)
{
    return g_api.provider_report != NULL ? &g_api : NULL;
}
