// SPDX-License-Identifier: GPL-3.0-or-later
/* Build 25480438. An explosion field's source is the active, typed ProcessExplosion call.
 * The field's identity is the constructor's native return value, never a guessed source,
 * template pointer, location, owner, time, array index or stock status number. */
#define HFNS_CREATE 0x13CD320u
#define HFNS_CREATE_RETURN 0x13C296Cu
#define HFNS_MANAGER 0x347CF20u
#define HFNS_TEMPLATE_TABLE 0x37C5E90u
#define HFNS_TEMPLATE_CAP 30u
#define HFNS_FIELDS 0xC8020u
#define HFNS_COUNT 0x120038u
#define HFNS_POOL_LIMIT ((0x120020u - HFNS_FIELDS) / 80u)
static const uint8_t kCsNsCreate[] = {0x4c,0x8b,0xdc,0x55,0x41,0x54,0x41,0x55,0x41,0x57,0x49,0x8d,0x6b,0xd1};
static const uint8_t kCsNsCreateCall[] = {0xe8,0xb4,0xa9,0x00,0x00};
/* The stock caller gives Create its own copy of the table recipe, not the table pointer. */
static const uint8_t kCsNsTemplateCopy[] = {0x0f,0x10,0x02,0x89,0x4c,0x24,0x38,0x41,0x8b,0x4e,0x6c,
    0x0f,0x29,0x45,0x50,0xf2,0x0f,0x10,0x42,0x20,0x48,0x8d,0x55,0x50,0xf2,0x0f,0x11,0x45,0x70};
static const uint8_t kCsNsSerial[] = {0x46,0x89,0xa4,0xf6,0x38,0x80,0x0c,0x00};
static const uint8_t kCsNsReturn[] = {0x41,0x8b,0xc4};
/* ProcessExplosion uses this row member and table; the loader zeros exactly 30 pointers. */
static const uint8_t kCsNsTemplateLookup[] = {0x41,0x8b,0x56,0x64,0x85,0xd2,0x74,0x7c,
    0x48,0x8b,0x94,0xd3,0x90,0x5e,0x7c,0x03};
static const uint8_t kCsNsTemplateClear[] = {0x48,0x8d,0x0d,0xee,0x4c,0x5d,0x02,0x41,0xb8,0xf0,0x00,0x00,0x00};
static const uint8_t kCsNsTemplateLoad[] = {0x48,0x8b,0x03,0x4b,0x8d,0x0c,0x80,0x41,0xff,0xc0,0x48,0x8d,0x14,0xc8,
    0x8b,0x04,0xc8,0x49,0x89,0x54,0xc5,0x00,0x44,0x3b,0x43,0x08,0x72,0xe4};

typedef uint32_t (*CsNsCreateFn)(uintptr_t, const void*, const float*, float, float, float,
    uint32_t, uint32_t, uint64_t, uint32_t);
typedef struct CsNsOrigin
{
    uint64_t world, generation, ownerBirth, sourceBirth;
    uintptr_t row, manager, fieldTemplate;
    const HfMod* owner;
    uint32_t source, templateId, creditedPlayer;
    HfmadExplosion request;
    HfsTarget nativeCaller;
    HfsFieldKey born;
    int attempted, projectile;
} CsNsOrigin;
typedef struct CsNsCatalogue
{
    uintptr_t row, fieldTemplate;
    const HfMod* owner;
    uint64_t generation;
    uint32_t templateId;
} CsNsCatalogue;
static CsNsCreateFn g_csNsCreateOriginal;
static CsNativeVolumeState g_csNsState;
static CsNsOrigin g_csNsReceipts[HFS_AREAS];
static CsNsCatalogue g_csNsCatalogue[EXP_VANILLA + EXP_MAX_NEW];
static uint64_t g_csNsGeneration;
static _Thread_local CsNsOrigin* g_csNsOrigin;
static int g_csNsCreateInstalled, g_csNsProcessInstalled, g_csNsCatalogueChanged;

#define HFNS_MIXED_FIELD

static int CsNsSourceBound(uint32_t type)
{
    if (type>=EXP_VANILLA+EXP_MAX_NEW) return 0;
    int result=0;
    AcquireSRWLockShared(&g_csLock);
    for (unsigned i=0;i<4;++i)
    {
        const HfsKey key={HF_STATUS_BIND_NATIVE_AREA,type,i};
        const CsResolvedSlot resolved=CsResolveSlotLocked(key,g_csNsCatalogue[type].generation);
        if (resolved.layer.id && HfsId(&g_cs,resolved.layer.id)) { result=1; break; }
    }
    ReleaseSRWLockShared(&g_csLock);
    return result;
}

static int CsNsNativeStockChoice(HfsKey key,HfStatusSlotChoice* out)
{
    if (key.source>=EXP_VANILLA+EXP_MAX_NEW || key.slot>=4) return 0;
    const CsNsCatalogue* source=g_csNsCatalogue+key.source;
    HfNativeStatusSlot slots[4];
    if (!source->fieldTemplate || SafeRead(source->fieldTemplate+offsetof(HfnrSpec,slots),slots,sizeof slots)) return 0;
    HfNativeStatusSlot stock={0};
    for (unsigned i=0;i<=key.slot && slots[i].id;++i)
        if (i==key.slot) stock=slots[i];
    if (stock.id>=128u) return 0;
    *out=(HfStatusSlotChoice){.size=sizeof *out,.kind=stock.id ? HF_STATUS_SLOT_STOCK : HF_STATUS_SLOT_EMPTY,
        .stock_id=stock.id,.strength=stock.id ? (float)stock.strength : 0.f};
    return 1;
}

typedef struct CsNsFieldPlan
{
    HfnrSpec spec;
    CsSlotSnapshot choices;
} CsNsFieldPlan;

static int CsNsReadCallerSpec(const CsNsOrigin* origin,const void* native,HfnrSpec* out)
{
    const uintptr_t spec=(uintptr_t)native, source=origin->fieldTemplate;
    if (!origin->templateId) return spec==source && !SafeRead(spec,out,sizeof *out);
    HfnrSpec original;
    return spec!=source && !SafeRead(source,&original,sizeof original) && original.type==origin->templateId &&
        !SafeRead(spec,out,sizeof *out) && !memcmp(out,&original,sizeof original);
}

static int CsNsPlanField(const CsNsOrigin* origin,const void* native,CsNsFieldPlan* out)
{
    if (!CsNsReadCallerSpec(origin,native,&out->spec)) return 0;
    out->choices=CsSnapshot(HF_STATUS_BIND_NATIVE_AREA,origin->source,origin->generation);
    if (!out->choices.replaceMask) return 1;
    HfNativeStatusSlot stock[4]={0};
    unsigned count=0;
    int ended=0;
    for (unsigned i=0;i<4;++i)
    {
        HfNativeStatusSlot s=out->spec.slots[i];
        ended|=!s.id;
        if (ended) s=(HfNativeStatusSlot){0};
        if (out->choices.replaceMask&(1u<<i))
        {
            const CsNativePair pair=out->choices.stock[i];
            s=(HfNativeStatusSlot){pair.id,(uint32_t)pair.strength};
        }
        if (s.id) stock[count++]=s;
    }
    memcpy(out->spec.slots,stock,sizeof stock);
    return 1;
}

static uintptr_t CsNsReadTemplate(uintptr_t row, uint32_t* id)
{
    uint32_t words[10];
    uintptr_t fieldTemplate = 0;
    return row && !SafeRead(row + 0x64u,id,sizeof *id) && *id && *id < HFNS_TEMPLATE_CAP &&
        !SafeRead(g_eventsGame + HFNS_TEMPLATE_TABLE + sizeof(uintptr_t) * *id,&fieldTemplate,sizeof fieldTemplate) &&
        fieldTemplate && !SafeRead(fieldTemplate,words,sizeof words) && words[0] == *id ? fieldTemplate : 0;
}

static uintptr_t CsNsTemplateFor(uint32_t source, uintptr_t row, const HfMod* owner, uint32_t* id)
{
    const HfnrTemplate* authored = CsNsAuthoredTemplate(source, owner);
    if (!authored) return CsNsReadTemplate(row,id);
    /* Never let this copied explosion select a vanilla field recipe. */
    *id = 0;
    uint32_t selector;
    return row && !SafeRead(row + EXP_NATIVE_FIELD_AT,&selector,sizeof selector) && !selector ? (uintptr_t)authored : 0;
}

static uint64_t CsNsTrack(uint32_t source, uintptr_t row, const HfMod* owner, uint32_t templateId, uintptr_t fieldTemplate)
{
    CsNsCatalogue* identity = &g_csNsCatalogue[source];
    if (!fieldTemplate && !identity->generation) return 0;
    if (identity->row != row || identity->owner != owner || identity->templateId != templateId ||
        identity->fieldTemplate != fieldTemplate || !identity->generation)
    {
        if (g_csNsGeneration == UINT64_MAX) return 0;
        *identity = (CsNsCatalogue){row,fieldTemplate,owner,++g_csNsGeneration,templateId};
        g_csNsCatalogueChanged = 1;
    }
    return fieldTemplate ? identity->generation : 0;
}

/* Caller holds the status lock. Publication is deferred to the game thread. */
static uint64_t CsNsRefreshSource(uint32_t source)
{
    const HfMod* owner = NULL;
    const uintptr_t row = CsInstalledExplosionRow(g_eventsGame,source,&owner);
    uint32_t id = 0;
    const uintptr_t fieldTemplate = CsNsTemplateFor(source,row,owner,&id);
    return CsNsTrack(source,row,owner,id,fieldTemplate);
}

static uint64_t CsNsPublishedGeneration(uint32_t source, const HfMod* mod)
{
    const CsNsCatalogue* identity = &g_csNsCatalogue[source];
    if (!identity->fieldTemplate) return 0;
    const HfMod* owner = NULL;
    const uintptr_t row = CsInstalledExplosionRow(g_eventsGame,source,&owner);
    uint32_t id = 0;
    return row && row == identity->row && owner == identity->owner &&
        (!owner || owner == mod || ModRank(mod) == RANK_EDITOR) &&
        CsNsTemplateFor(source,row,owner,&id) == identity->fieldTemplate && id == identity->templateId ? identity->generation : 0;
}

static int CsNsBegin(uintptr_t caller, void* queue, uint64_t request, CsNsOrigin* origin)
{
    if (!CsOnGameThread() || !CsLifecycleAllowed() || caller != HFMAD_GATHER_RETURN || g_csNsCreateInstalled != 1) return 0;
    HfcTime time;
    HfmadFrame frame = {0};
    HfmadExplosion source;
    if (CsNativeMissionTime(&time) != HFC_ACTIVE || !EvpPtr(g_eventsGame + COVER_EXPLOSIONS,&frame.explosionQueue) ||
        !HfmadRequestRead(CsManagedAreaRead,NULL,frame,queue,request,&source) ||
        source.type >= EXP_VANILLA + EXP_MAX_NEW) return 0;
    const HfMod* owner;
    uintptr_t row = CsInstalledExplosionRow(g_eventsGame,source.type,&owner), manager = 0;
    uint32_t templateId = 0;
    const uintptr_t fieldTemplate = CsNsTemplateFor(source.type,row,owner,&templateId);
    if (!fieldTemplate || !EvpPtr(g_eventsGame + HFNS_MANAGER,&manager)) return 0;
    AcquireSRWLockExclusive(&g_csLock);
    const uint64_t generation = CsNsTrack(source.type,row,owner,templateId,fieldTemplate);
    ReleaseSRWLockExclusive(&g_csLock);
    if (!generation) return 0;
    *origin = (CsNsOrigin){.world=time.world,.generation=generation,.row=row,.manager=manager,
        .fieldTemplate=fieldTemplate,.owner=owner,.source=source.type,.templateId=templateId,.request=source};
    return 1;
}

static int CsNsZeroField(uintptr_t row, const uint64_t* mask)
{
    uint32_t slots[8];
    return !mask[0] && !mask[1] && !SafeRead(row + 0x28u,slots,sizeof slots) &&
        HfnvZeroField(mask,slots);
}

static int CsNsReadFieldKind(uintptr_t row, int* supported)
{
    uint64_t mask[2];
    if (SafeRead(row + 8,mask,sizeof mask)) return 0;
    *supported = ((mask[0] & ~UINT64_C(1)) || mask[1]) ? HFNV_STOCK_FIELD :
        (CsNsZeroField(row,mask) ? HFNV_ZERO_ONLY_FIELD : 0);
    return 1;
}

/* Active records compact when an earlier field ends. Bounds exclude the following storage;
 * if the table cannot be read, do not deliver. Zero is a valid native serial. */
static uintptr_t CsNsFieldRow(uintptr_t manager, uint32_t serial)
{
    uint32_t count = 0, found = 0;
    uintptr_t row = 0;
    if (!manager || SafeRead(manager + HFNS_COUNT,&count,sizeof count) || count > HFNS_POOL_LIMIT) return 0;
    for (uint32_t i = 0; i < count; ++i)
    {
        uint32_t observed;
        const uintptr_t at = manager + HFNS_FIELDS + (uintptr_t)i * 80u;
        if (SafeRead(at + 0x18u,&observed,sizeof observed)) return 0;
        if (observed != serial) continue;
        if (++found > 1) return 0;
        row = at;
    }
    return row;
}

static int CsNsField(uintptr_t manager, uint32_t serial, int* supported)
{
    const uintptr_t row = CsNsFieldRow(manager,serial);
    return row && (!supported || CsNsReadFieldKind(row,supported));
}

static int CsNsOriginFactsCurrent(const CsNsOrigin* o, uint32_t serial, uint64_t world)
{
    const HfMod* owner;
    uintptr_t manager;
    uint32_t templateId;
    return o && o->source < EXP_VANILLA + EXP_MAX_NEW && world && world == o->world &&
        EvpPtr(g_eventsGame + HFNS_MANAGER,&manager) && manager == o->manager &&
        g_csNsCatalogue[o->source].generation == o->generation &&
        CsInstalledExplosionRow(g_eventsGame,o->source,&owner) == o->row && owner == o->owner &&
        CsNsTemplateFor(o->source,o->row,owner,&templateId) == o->fieldTemplate && templateId == o->templateId &&
        CsNsField(manager,serial,NULL);
}

static int CsNsCurrentOrigin(const CsNsOrigin* o, uint32_t serial)
{
    HfcTime time;
    return o && o->source < EXP_VANILLA + EXP_MAX_NEW && CsOnGameThread() && CsLifecycleAllowed() &&
        CsNativeMissionTime(&time) == HFC_ACTIVE && CsNsOriginFactsCurrent(o,serial,time.world);
}

typedef struct CsNsArgs
{
    uintptr_t context;
    const void* spec;
    const float* point;
    float p, q, r;
    uint32_t s, t;
    uint64_t credit;
    uint32_t source;
} CsNsArgs;

static int CsNsRecordBorn(CsNsOrigin* origin,uint32_t serial,const CsNsFieldPlan* plan)
{
    int supported = 0;
    if (!origin || !CsNsCurrentOrigin(origin,serial) ||
        !CsNsField(origin->manager,serial,&supported) || !supported || !CsSlotsHaveNamed(&plan->choices)) return 0;
    HfNativeStatusSlot slots[4];
    const uintptr_t row=CsNsFieldRow(origin->manager,serial);
    if (!row || SafeRead(row+0x28u,slots,sizeof slots) || memcmp(slots,plan->spec.slots,sizeof slots)) return 0;
    HfsFieldKey key=CsNativeVolumeBornPicked(&g_csNsState,origin->world,origin->source,origin->generation,serial,plan->choices.named);
    if (!HfnvOwned(key) || !key.incarnation) return 0;
    const unsigned i=key.field-HFNV_DOMAIN;
    origin->born=key;
    g_csNsReceipts[i]=*origin;
    g_csNsState.fields[i].zeroOnly = supported == HFNV_ZERO_ONLY_FIELD;
    return 1;
}

static uint32_t CsNsForwardCreate(uintptr_t caller, const CsNsArgs* args)
{
    CsNsOrigin* origin=caller==HFNS_CREATE_RETURN ? g_csNsOrigin : NULL;
    _Alignas(16) CsNsFieldPlan plan;
    const int planned=origin && origin->templateId && origin->request.creditor==args->credit &&
        origin->request.source==args->source && CsNsPlanField(origin,args->spec,&plan);
    const void* spec=planned && plan.choices.replaceMask ? &plan.spec : args->spec;
    const uint32_t serial=g_csNsCreateOriginal(args->context,spec,args->point,args->p,args->q,args->r,
        args->s,args->t,args->credit,args->source);
    if (planned && g_csNsOrigin==origin) (void)CsNsRecordBorn(origin,serial,&plan);
    return serial;
}

static uint32_t CsNsCreate(uintptr_t a, const void* spec, const float* point, float p, float q, float r, // lint-ok: R12 exactly mirrors the native field constructor
    uint32_t s, uint32_t t, uint64_t credit, uint32_t source)
{
    const uintptr_t caller = (uintptr_t)__builtin_return_address(0);
    const CsNsArgs args = {a,spec,point,p,q,r,s,t,credit,source};
    return CsNsForwardCreate(caller >= g_eventsGame ? caller - g_eventsGame : 0,&args);
}

/* Keep effect expiry independent of native field lifetime. This removes only future pulses. */
static const CsNsOrigin* CsNsReceiptOf(const HfnvField* field)
{
    if (!field || !HfnvOwned(field->key)) return NULL;
    const unsigned i = field->key.field - HFNV_DOMAIN;
    const CsNsOrigin* origin = &g_csNsReceipts[i];
    return HfnvSameField(g_csNsState.fields[i].key,field->key) && field->key.incarnation &&
        field->source == origin->source && field->generation == origin->generation &&
        field->key.world == origin->world ? origin : NULL;
}

static int CsNsCurrentReceipt(const HfnvField* field)
{
    const CsNsOrigin* origin = CsNsReceiptOf(field);
    return origin && CsNsCurrentOrigin(origin,field->serial);
}

/* Stock fields are born inside ProcessExplosion. Only publish their projectile
 * proof after that call returns with the queue observation still unambiguous. */
static void CsNsPublishStockProjectile(const CsNsOrigin* origin)
{
    if (!origin->templateId || !origin->projectile || !origin->creditedPlayer || !HfnvOwned(origin->born)) return;
    const unsigned i=origin->born.field-HFNV_DOMAIN;
    const HfnvField* field=g_csNsState.fields+i;
    CsNsOrigin* receipt=g_csNsReceipts+i;
    if (HfnvSameField(origin->born,field->key) && HfnvSameField(origin->born,receipt->born) &&
        receipt->creditedPlayer==origin->creditedPlayer && CsNsCurrentReceipt(field)) receipt->projectile=1;
}

static void CsNsRetireVanished(void)
{
    for (unsigned i = 0; i < HFS_AREAS; ++i)
    {
        HfnvField f = g_csNsState.fields[i];
        if (!f.key.incarnation || CsNsCurrentReceipt(&f)) continue;
        CsNativeVolumeRetire(&g_csNsState,f.key);
        g_csNsReceipts[i] = (CsNsOrigin){0};
    }
}
