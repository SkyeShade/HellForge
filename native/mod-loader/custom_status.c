/* Keep the catalogue and choices usable without placing a custom ID in a game table. */
#include "custom_status_core.h"
#include "native_status_volume.h"
#include "custom_status_clock.h"
#include "custom_status_health_receipt.h"
#define HF_CS_TRANSACTION
#define HF_CS_AUTHORED_ELIGIBILITY
#define HF_CS_RETIREMENT_RESERVATION
#define HF_CS_NAMED_SAVE
#define HF_CS_ACTIVE_QUERY
#define HF_CS_HEALTH_DISPATCH

#define CS_METADATA_MAX 1024u
typedef struct CsMetadata
{
    char mod[HFS_NAME], name[HFS_NAME], title[HFS_TITLE];
    HfStatusEligible eligible;
    void* user;
    HfStatusEffectBegin begin;
    HfStatusEffectFinish end;
    int retiring;
} CsMetadata;

typedef struct CsPulse
{
    HfsFieldKey field;
    HfsTarget shooter, indirectOwner;
    uint64_t generation, peer, sourceBirth, resource;
    uint32_t source, creditedPlayer, damage, unit, group, actorName, root;
    float scale, carry;
    double next;
} CsPulse;

typedef struct CsEffect
{
    HfMod* owner;
    uint32_t id;
    uint64_t world, token, sequence;
    HfStatusContact contact;
    uint32_t recipientKind;
    HfStatusEffectFinish end;
    void* user;
    CsPulse pulse;
} CsEffect;

static SRWLOCK g_csLock = SRWLOCK_INIT;
static CONDITION_VARIABLE g_csIdle = CONDITION_VARIABLE_INIT;
static HfMod* g_csInFlight;
static _Thread_local int g_csInRule, g_csCheckingRecipient;
static int CsOnGameThread(void) { return g_gameThread != 0 && GetCurrentThreadId() == g_gameThread; }
static HfsState g_cs;
static CsMetadata g_csMetadata[CS_METADATA_MAX];
static CsEffect g_csEffects[HFS_INSTANCES];
static uint32_t g_csEffectCount;
static uint64_t g_csEffectSequence, g_csInstanceWorld;
/* Only a verified adapter with a game-thread clock and a retirement handoff may arm author side effects. */
static int g_csEffectsReady;
static void (*g_csNativePulseEmit)(const CsEffect*,double,float*);

typedef struct CsNamedSave
{
    HfMod* editor;
    HfsKey key;
    HfsLayer oldEditor, oldAuthor, next;
    uint64_t receipt, sourceGeneration;
    unsigned thread;
    int cancelled;
} CsNamedSave;
static CsNamedSave g_csNamedSave;
static uint64_t g_csNamedSaveSequence;

typedef struct CsSavedSlot
{
    HfsKey key;
    HfMod* editor;
    uint64_t generation;
    HfStatusSlotChoice choice;
} CsSavedSlot;

typedef struct CsSlotSave
{
    HfMod* editor;
    HfsKey key;
    HfsLayer oldEditor, oldAuthor;
    HfStatusSlotChoice next;
    uint64_t receipt, generation;
    uint32_t definition, thread;
    int cancelled;
} CsSlotSave;

static CsSavedSlot g_csSlots[HFS_BINDINGS];
static uint32_t g_csSlotCount;
static uint32_t g_csExclusiveMask;
static CsSlotSave g_csSlotSave;
static int (*g_csStockIdOk)(uint32_t);
static int (*g_csNativeStockChoice)(HfsKey,HfStatusSlotChoice*);
static void (*g_csWantNativeCredit)(void);

static void CsForgetSlotsLocked(const HfMod* mod)
{
    if (g_csSlotSave.editor == mod) g_csSlotSave.cancelled = 1;
    for (uint32_t i = 0; i < g_csSlotCount;)
        if (g_csSlots[i].editor == mod) g_csSlots[i] = g_csSlots[--g_csSlotCount];
        else i++;
}

/* The adapter returns its nonrecycled source + ownership generation, or zero if the exact editor/source is unavailable.
 * This is a private read of adapter state serialized by g_csLock, not game/author code. Lifetime changes must take the
 * same lock. Leave absent until an exact source adapter supplies that contract. */
static uint64_t (*g_csReadyGeneration)(const HfMod*, HfsKey);
/* Zero until a reviewed source/slot adapter is installed. */
static int (*g_csReady)(const HfMod*, HfsKey);
static int (*g_csRecipientValid)(uint64_t world, HfsTarget target); /* live incarnation and authority, adapter-owned */
static int (*g_csNativeAreaRecipientValid)(uint64_t world, HfsTarget target);
static int (*g_csSplashRecipientValid)(uint64_t world, HfsTarget target);
static int (*g_csCanBindSplash)(const HfMod*, uint32_t);
static int (*g_csCanBindHit)(const HfMod*, uint32_t);
static int (*g_csCanBindBeam)(const HfMod*, uint32_t);
static int (*g_csCanBindSpray)(const HfMod*, uint64_t);
static int (*g_csCanBindNativeArea)(const HfMod*, uint32_t);
static int (*g_csCanBindArc)(const HfMod*, uint32_t);
static int (*g_csWorldClock)(uint64_t* world, double* now);

#ifdef HF_MOD_LOADER
/* The loader already pins the build, game state and behaviour clock. Delivery adapters still install separately. */
static HfcEpoch g_csNativeEpoch;

static int CsClockRead(uintptr_t at, void* out, size_t size) { return !SafeRead(at, out, size); }

static inline HfcState CsNativeMissionTime(HfcTime* time)
{
    *time = (HfcTime){0};
    if (!CsOnGameThread() || strcmp(g_build, "25480438") || !g_eventsGame) return HFC_UNKNOWN;
    const HfcSource source = {g_eventsGame + EVT_STATE_GAME, g_eventsGame + BHV_CLOCK, EVT_STATE_AT,
        offsetof(HfClock, now), HF_STATE_MISSION};
    HfcSample sample;
    const HfcState state = HfcReadPinned(&source, CsClockRead, &sample);
    if (!HfcObserve(&g_csNativeEpoch, &sample, time) && state == HFC_ACTIVE) return HFC_UNKNOWN;
    return state;
}

static inline int CsNativeWorldClock(uint64_t* world, double* now)
{
    HfcTime time;
    const HfcState state = CsNativeMissionTime(&time);
    *world = time.world;
    *now = (double)time.microseconds / 1000000.0;
    return state != HFC_UNKNOWN;
}
#endif

static uint32_t ApiRegisterStatus(HfMod* mod, const HfStatusDef* def)
{
    if (!mod || ModGone(mod) || !def || def->size < HF_STATUS_DEF_BASE_SIZE || !def->eligible || g_callingMod != mod) return 0;
    HfStatusEffectBegin begin = def->size >= sizeof *def ? def->begin : NULL;
    HfStatusEffectFinish end = def->size >= sizeof *def ? def->end : NULL;
    if ((begin == NULL) != (end == NULL)) return 0;
    int liveInit = mod->staging && g_liveSetup == mod;
    if (!g_modsSettingUp && !liveInit) return 0;
    AcquireSRWLockExclusive(&g_csLock);
    HfsDefinitionPhase phase = liveInit ? HFS_LIVE_STAGE : HFS_BOOT_STAGE;
    uint32_t id = !ModGone(mod) && g_cs.next < CS_METADATA_MAX ?
        HfsDefine(&g_cs, mod, mod->id, def->name, def->title, def->duration, phase) : 0;
    if (id)
    {
        const HfsDefinition* defined = HfsRawId(&g_cs, id);
        CsMetadata* m = &g_csMetadata[id - 1];
        snprintf(m->mod, sizeof m->mod, "%s", mod->id);
        snprintf(m->name, sizeof m->name, "%s", defined->name);
        snprintf(m->title, sizeof m->title, "%s", defined->title);
        m->eligible = def->eligible;
        m->user = def->user;
        m->begin = begin;
        m->end = end;
        m->retiring = 0;
    }
    ReleaseSRWLockExclusive(&g_csLock);
    if (!id) ApiLog(mod, "register_status: invalid or duplicate definition, or the catalogue is full");
    return id;
}

/* Like the other content kinds, the strings may be read after this call. Do not recycle them on live unload. */
static int CsContent(uint32_t* index, uint32_t size, HfContent* out)
{
    int found = 0;
    AcquireSRWLockShared(&g_csLock);
    for (uint32_t i = 0; i < g_cs.definitionCount && !found; i++)
    {
        const HfsDefinition* d = &g_cs.definitions[i];
        if (d->pending || (*index)-- != 0) continue;
        const CsMetadata* m = &g_csMetadata[d->id - 1];
        *out = (HfContent){0};
        out->size = size;
        out->kind = HF_KIND_CUSTOM_STATUS;
        out->id = d->id;
        out->mod = m->mod;
        out->name = m->name;
        out->title = m->title;
        found = 1;
    }
    ReleaseSRWLockShared(&g_csLock);
    return found;
}

static int CsLifecycleAllowed(void) { return !g_csInRule && !g_csCheckingRecipient; }

/* Close the current generation before waiting for its last callback. Keep its catalogue strings until commit. */
static void CsCloseOwnerLocked(const HfMod* mod)
{
    if (!mod) return;
    CsForgetSlotsLocked(mod);
    if (g_csNamedSave.editor == mod) g_csNamedSave.cancelled = 1;
    for (uint32_t i = 0; i < g_cs.definitionCount; i++)
    {
        const HfsDefinition* d = &g_cs.definitions[i];
        if (d->owner != mod) continue;
        CsMetadata* m = &g_csMetadata[d->id - 1];
        m->eligible = NULL;
        m->user = NULL;
        m->begin = NULL;
        m->end = NULL;
        m->retiring = 0;
    }
}

static int CsHasEffectsLocked(const HfMod* mod)
{
    for (uint32_t i = 0; i < g_csEffectCount; i++)
        if (g_csEffects[i].owner == mod) return 1;
    return 0;
}

static int CsNeedsRetirementStepLocked(const HfMod* mod)
{
    if (CsHasEffectsLocked(mod)) return 1;
    for (uint32_t i = 0; g_csEffectsReady && i < g_cs.definitionCount; i++)
    {
        const HfsDefinition* d = &g_cs.definitions[i];
        if (d->owner == mod && g_csMetadata[d->id - 1].begin) return 1;
    }
    return 0;
}

static inline int CsNeedsRetirementStep(const HfMod* const* old, size_t count)
{
    AcquireSRWLockShared(&g_csLock);
    int found = 0;
    for (size_t i = 0; i < count && !found; i++) found = CsNeedsRetirementStepLocked(old[i]);
    ReleaseSRWLockShared(&g_csLock);
    return found;
}

static void CsSetRetirementLocked(const HfMod* const* old, size_t count, int value)
{
    for (uint32_t i = 0; i < g_cs.definitionCount; i++)
    {
        const HfsDefinition* d = &g_cs.definitions[i];
        for (size_t j = 0; j < count; j++)
            if (d->owner == old[j]) { g_csMetadata[d->id - 1].retiring = value; break; }
    }
}

static int CsCanReserveLocked(const HfMod* old)
{
    return g_csInFlight != old && !CsHasEffectsLocked(old) && (!CsNeedsRetirementStepLocked(old) || CsOnGameThread());
}

/* Preserve reversible setup: never end an active author effect just to make a fallible transaction proceed. */
static inline int CsReserveRetirement(const HfMod* const* old, size_t count)
{
    if (!CsLifecycleAllowed()) return 0;
    AcquireSRWLockExclusive(&g_csLock);
    int ok = 1;
    for (size_t i = 0; i < count && ok; i++) ok = CsCanReserveLocked(old[i]);
    if (ok) CsSetRetirementLocked(old, count, 1);
    ReleaseSRWLockExclusive(&g_csLock);
    return ok;
}

static inline void CsCancelRetirement(const HfMod* const* old, size_t count)
{
    AcquireSRWLockExclusive(&g_csLock);
    CsSetRetirementLocked(old, count, 0);
    ReleaseSRWLockExclusive(&g_csLock);
}

static int CsUnreservedEffectOwnerLocked(const HfMod* mod)
{
    for (uint32_t i = 0; g_csEffectsReady && i < g_cs.definitionCount; i++)
    {
        const HfsDefinition* d = &g_cs.definitions[i];
        const CsMetadata* m = &g_csMetadata[d->id - 1];
        if (d->owner == mod && m->begin && !m->retiring) return 1;
    }
    return 0;
}

static int CsForget(const HfMod* mod)
{
    if (!mod || !CsLifecycleAllowed()) return 0;
    AcquireSRWLockExclusive(&g_csLock);
    if (CsHasEffectsLocked(mod))
    {
        ReleaseSRWLockExclusive(&g_csLock);
        return 0;
    }
    CsCloseOwnerLocked(mod);
    while (g_csInFlight == mod) SleepConditionVariableSRW(&g_csIdle, &g_csLock, INFINITE, 0);
    HfsForget(&g_cs, mod);
    ReleaseSRWLockExclusive(&g_csLock);
    return 1;
}

/* Old and new owners form a single catalogue change, after the transaction can no longer refuse. */
static int CsCommitOwners(const HfMod* const* old, size_t oldCount, const HfMod* const* added, size_t addedCount)
{
    if (!CsLifecycleAllowed()) return 0;
    AcquireSRWLockExclusive(&g_csLock);
    for (size_t i = 0; i < oldCount; i++)
        if (CsHasEffectsLocked(old[i]) || CsUnreservedEffectOwnerLocked(old[i]))
        {
            ReleaseSRWLockExclusive(&g_csLock);
            return 0;
        }
    for (size_t i = 0; i < oldCount; i++) CsCloseOwnerLocked(old[i]);
    while (g_csInFlight)
    {
        size_t i = 0;
        while (i < oldCount && old[i] != g_csInFlight) i++;
        if (i == oldCount) break;
        SleepConditionVariableSRW(&g_csIdle, &g_csLock, INFINITE, 0);
    }
    for (size_t i = 0; i < oldCount; i++) HfsForget(&g_cs, old[i]);
    for (size_t i = 0; i < addedCount; i++) HfsPublish(&g_cs, added[i]);
    ReleaseSRWLockExclusive(&g_csLock);
    return 1;
}

static int CsKey(const HfStatusBindingTarget* t, HfsKey* key)
{
    if (!t || t->size < sizeof *t || t->reserved) return 0;
    *key = (HfsKey){t->kind, t->source, t->slot};
    return HfsKeyValid(*key);
}

static void CsChoice(const HfsLayer* layer, char name[HFS_NAME], float* strength)
{
    if (!layer || !HfsId(&g_cs, layer->id)) return;
    *strength = layer->strength;
    snprintf(name, HFS_NAME, "%s", g_csMetadata[layer->id - 1].name);
}

static int CsReadMixedNamedLocked(HfMod*,HfsKey,HfStatusBindingValue*);

static void CsReadAreaOrLegacyLocked(HfMod* mod,HfsKey key,HfStatusBindingValue* value)
{
    const HfsBinding* binding = HfsBindingOf(&g_cs, key);
    if (binding && binding->editor.owner)
    {
        value->flags |= HF_STATUS_BIND_OVERRIDDEN;
        if (binding->editor.id && !HfsId(&g_cs, binding->editor.id))
        {
            value->flags |= HF_STATUS_BIND_UNAVAILABLE;
            snprintf(value->unavailable, HFS_NAME, "%s", g_csMetadata[binding->editor.id - 1].name);
        }
    }
    CsChoice(HfsRead(&g_cs, key, 0), value->current, &value->current_strength);
    CsChoice(HfsRead(&g_cs, key, 1), value->base, &value->base_strength);
    if ((value->flags & HF_STATUS_BIND_READY) && !ModGone(mod) && ModRank(mod) == RANK_EDITOR && g_csReadyGeneration)
        value->source_generation = g_csReadyGeneration(mod, key);
}

static int ApiGetStatusBinding(HfMod* mod, const HfStatusBindingTarget* target, HfStatusBindingValue* out)
{
    HfsKey key;
    if (!mod || ModGone(mod) || !out || out->size < HF_STATUS_BIND_BASE_SIZE || !CsKey(target, &key)) return 0;
    HfStatusBindingValue value = {0};
    value.size = out->size;
    if (!mod->staging && g_csReady && g_csReady(mod, key)) value.flags |= HF_STATUS_BIND_READY;
    AcquireSRWLockShared(&g_csLock);
    if (CsReadMixedNamedLocked(mod,key,&value))
    {
        ReleaseSRWLockShared(&g_csLock);
        memcpy(out,&value,value.size >= sizeof value ? sizeof value : HF_STATUS_BIND_BASE_SIZE);
        return 1;
    }
    CsReadAreaOrLegacyLocked(mod,key,&value);
    ReleaseSRWLockShared(&g_csLock);
    memcpy(out, &value, value.size >= sizeof value ? sizeof value : HF_STATUS_BIND_BASE_SIZE);
    return 1;
}

static const HfsLayer kCsNoChoice = {0};

static int CsSameKey(HfsKey a, HfsKey b)
{
    return a.kind == b.kind && a.source == b.source && a.slot == b.slot;
}

static int CsSameLayer(HfsLayer a, HfsLayer b)
{
    return a.owner == b.owner && a.id == b.id && a.strength == b.strength;
}

static int CsChoiceWriterLocked(HfsKey key, int creates)
{
    if (g_csSlotSave.editor && !g_csSlotSave.cancelled && CsSameKey(g_csSlotSave.key,key)) return 0;
    const CsNamedSave* pending = &g_csNamedSave;
    if (!pending->editor || pending->cancelled) return 1;
    if (CsSameKey(pending->key, key)) return 0;
    return !creates || !pending->next.owner || HfsBindingOf(&g_cs, pending->key) || HfsBindingOf(&g_cs, key) ||
        g_cs.bindingCount < HFS_BINDINGS - 1;
}

static int CsDefinitionSelectableLocked(uint32_t id)
{
    return HfsId(&g_cs, id) && !g_csMetadata[id - 1].retiring;
}

#include "custom_status_slot.inc"

static int CsLoadPendingChoiceLocked(HfMod* mod, const char* name, float strength, HfsLayer* out)
{
    const HfsDefinition* def = HfsDefinitionOf(&g_cs, name);
    uint32_t id = def ? def->id : 0;
    if (id ? !CsDefinitionSelectableLocked(id) || !isfinite(strength) || strength <= 0 || strength > 1000 :
        (name && name[0]) || strength != 0) return 0;
    *out = name ? (HfsLayer){mod, id, strength} : kCsNoChoice;
    return 1;
}

static uint64_t CsPrepareSaveLocked(HfMod* mod, HfsKey key, const char* name, float strength,
    uint64_t expectedGeneration, uint32_t expectedDefinition)
{
    if (ModGone(mod) || mod->staging || !g_csReadyGeneration ||
        (g_csNamedSave.editor && !g_csNamedSave.cancelled) ||
        (g_csSlotSave.editor && !g_csSlotSave.cancelled) || g_csNamedSaveSequence == UINT64_MAX) return 0;
    const uint64_t generation = g_csReadyGeneration(mod, key);
    if (generation != expectedGeneration) return 0;
    const HfsBinding* b = HfsBindingOf(&g_cs, key);
    if (b ? b->editor.owner && b->editor.owner != mod : name && g_cs.bindingCount >= HFS_BINDINGS) return 0;
    HfsLayer next;
    if (!CsLoadPendingChoiceLocked(mod, name, strength, &next) || next.id != expectedDefinition) return 0;
    const uint64_t token = ++g_csNamedSaveSequence;
    g_csNamedSave = (CsNamedSave){mod, key, b ? b->editor : kCsNoChoice, b ? b->author : kCsNoChoice, next,
        token, generation, GetCurrentThreadId(), 0};
    return token;
}

/* The old layer, including its missing definition ID, stays authoritative until finish. */
static uint64_t ApiPrepareStatusBinding(HfMod* mod, const HfStatusBindingTarget* target, const char* name, float strength,
    uint64_t expectedGeneration, uint32_t expectedDefinition)
{
    HfsKey key;
    if (!mod || ModGone(mod) || mod->staging || ModRank(mod) != RANK_EDITOR || !expectedGeneration || !CsKey(target, &key)) return 0;
    AcquireSRWLockExclusive(&g_csLock);
    const uint64_t token = CsPrepareSaveLocked(mod, key, name, strength, expectedGeneration, expectedDefinition);
    ReleaseSRWLockExclusive(&g_csLock);
    return token;
}

static int CsWriteSavedNamedLayer(HfMod* mod,const CsNamedSave* pending)
{
    const HfsLayer next=pending->next;
    const int native=pending->key.kind==HF_STATUS_BIND_NATIVE_AREA;
    CsSavedSlot* slot=native ? CsSavedSlotLocked(pending->key) : NULL;
    if (slot && slot->editor!=mod) return 0;
    const int ok=next.owner ? HfsBind(&g_cs,pending->key,mod,next.id,next.strength,1) :
        HfsUnbind(&g_cs,pending->key,mod,1);
    if (!ok) return 0;
    if (slot) *slot=g_csSlots[--g_csSlotCount];
    if (native && next.id && g_csWantNativeCredit) g_csWantNativeCredit();
    return 1;
}

static int CsCommitSavedLayerLocked(HfMod* mod,const CsNamedSave* pending)
{
    if (pending->cancelled || ModGone(mod) || mod->staging || ModRank(mod) != RANK_EDITOR || !g_csReadyGeneration ||
        g_csReadyGeneration(mod, pending->key) != pending->sourceGeneration) return 0;
    const HfsBinding* b = HfsBindingOf(&g_cs, pending->key);
    if (!CsSameLayer(b ? b->editor : kCsNoChoice, pending->oldEditor) ||
        !CsSameLayer(b ? b->author : kCsNoChoice, pending->oldAuthor)) return 0;
    const HfsLayer next = pending->next;
    if (next.id && !CsDefinitionSelectableLocked(next.id)) return 0;
    return CsWriteSavedNamedLayer(mod,pending);
}

static uint32_t CsFinishSaveLocked(HfMod* mod, uint64_t receipt, int saved)
{
    const CsNamedSave pending = g_csNamedSave;
    if (pending.editor != mod || pending.receipt != receipt || pending.thread != GetCurrentThreadId()) return HF_STATUS_SAVE_INVALID;
    g_csNamedSave = (CsNamedSave){0};
    if (!saved) return HF_STATUS_SAVE_CANCELLED;
    return CsCommitSavedLayerLocked(mod, &pending) ? HF_STATUS_SAVE_COMMITTED : HF_STATUS_SAVE_STALE;
}

static uint32_t ApiFinishStatusBinding(HfMod* mod, uint64_t receipt, int saved)
{
    if (!mod || !receipt || (saved != 0 && saved != 1)) return HF_STATUS_SAVE_INVALID;
    AcquireSRWLockExclusive(&g_csLock);
    const uint32_t result = g_csSlotSave.receipt == receipt ? CsFinishSlotLocked(mod,receipt,saved) :
        CsFinishSaveLocked(mod, receipt, saved);
    ReleaseSRWLockExclusive(&g_csLock);
    return result;
}

static int CsWriteBindingLocked(HfMod* mod, HfsKey key, const char* name, float strength, int editor)
{
    if (ModGone(mod) || mod->staging || !CsChoiceWriterLocked(key, name != NULL)) return 0;
    if (!name) return HfsUnbind(&g_cs, key, mod, editor);
    const HfsDefinition* def = HfsDefinitionOf(&g_cs, name);
    const int ok=(def || !name[0]) && HfsBind(&g_cs,key,mod,def ? def->id : 0,strength,editor);
    if (ok && def && key.kind==HF_STATUS_BIND_NATIVE_AREA && g_csWantNativeCredit) g_csWantNativeCredit();
    return ok;
}

static int CsNativeAuthorBinding(const HfMod* mod, HfsKey key)
{
    int (*canBind)(const HfMod*, uint32_t) = key.kind == HF_STATUS_BIND_HIT ? g_csCanBindHit :
        key.kind == HF_STATUS_BIND_SPLASH ? g_csCanBindSplash :
        key.kind == HF_STATUS_BIND_NATIVE_AREA ? g_csCanBindNativeArea :
        key.kind == HF_STATUS_BIND_BEAM ? g_csCanBindBeam :
        key.kind == HF_STATUS_BIND_ARC ? g_csCanBindArc : NULL;
    return g_callingMod == mod && ((key.source <= UINT32_MAX && canBind && canBind(mod,(uint32_t)key.source)) ||
        (key.kind == HF_STATUS_BIND_SPRAY && g_csCanBindSpray && g_csCanBindSpray(mod,key.source)));
}

static int ApiSetStatusBinding(HfMod* mod, const HfStatusBindingTarget* target, const char* name, float strength, uint32_t reserved)
{
    HfsKey key;
    if (!mod || ModGone(mod) || reserved || !CsKey(target, &key)) return 0;
    const int editor = ModRank(mod) == RANK_EDITOR;
    const int ready = !mod->staging && g_csReady && g_csReady(mod, key);
    AcquireSRWLockExclusive(&g_csLock);
    const int nativeAuthor = CsNativeAuthorBinding(mod,key);
    const int available = ready || (!editor && nativeAuthor);
    const int ok = available && CsWriteBindingLocked(mod, key, name, strength, editor);
    ReleaseSRWLockExclusive(&g_csLock);
    if (!ok) ApiLog(mod, available ? "set_status_binding: invalid name, strength, owner or capacity" :
        "set_status_binding: delivery is unavailable for this source and slot");
    return ok;
}


typedef struct CsContactProfile
{
    int (*read)(const void*,HfStatusReceiverProfile*);
    const void* scope;
    int (*stage)(const void*,HfMod*,const HfStatusNativePulse*,CsPulse*);
} CsContactProfile;

typedef struct CsContact
{
    HfsKey key;
    HfsTarget target;
    HfsFieldKey field;
    uint64_t world;
    double now;
    float weight;
    const HfsLayer* captured;
    uint64_t sourceGeneration;
    int zeroNativeDepth;
    CsContactProfile profile;
} CsContact;

static const HfsLayer* CsContactLayer(const CsContact* c)
{
    if (c->captured)
    {
        const CsResolvedSlot current = CsResolveSlotLocked(c->key,c->sourceGeneration);
        return CsSameLayer(*c->captured,current.layer) ? c->captured : NULL;
    }
    if (c->key.kind != HF_STATUS_BIND_AREA && c->key.kind != HF_STATUS_BIND_NATIVE_AREA) return HfsRead(&g_cs, c->key, 0);
    const HfsArea* area = HfsAreaOf(&g_cs, c->field);
    return area && c->now < area->until && area->source == c->key.source && area->kind == c->key.kind ? &area->slots[c->key.slot] : NULL;
}

typedef struct CsDecision
{
    HfMod* owner;
    HfsLayer layer;
    HfStatusEligible eligible;
    void* user;
    HfStatusEffectBegin begin;
    HfStatusEffectFinish end;
} CsDecision;

static CsDecision CsBeginDecision(const CsContact* c)
{
    CsDecision d = {0};
    AcquireSRWLockExclusive(&g_csLock);
    const HfsLayer* layer = CsContactLayer(c);
    const HfsDefinition* def = layer ? HfsId(&g_cs, layer->id) : NULL;
    HfMod* mod = def ? (HfMod*)def->owner : NULL;
    if (!g_csInFlight && mod && !ModGone(mod) && !mod->staging && !ModGone((const HfMod*)layer->owner))
    {
        const CsMetadata* m = &g_csMetadata[def->id - 1];
        if (m->eligible && !m->retiring)
        {
            d = (CsDecision){mod, *layer, m->eligible, m->user, m->begin, m->end};
            g_csInFlight = mod;
        }
    }
    ReleaseSRWLockExclusive(&g_csLock);
    return d;
}

static int CsDecisionCurrentLocked(const CsContact* c, const CsDecision* d)
{
    const HfsLayer* layer = CsContactLayer(c);
    return !ModGone(d->owner) && layer && !ModGone((const HfMod*)layer->owner) && layer->id == d->layer.id &&
        g_csMetadata[d->layer.id - 1].eligible && !g_csMetadata[d->layer.id - 1].retiring &&
        layer->owner == d->layer.owner && layer->strength == d->layer.strength;
}

static void CsReleaseLeaseLocked(void)
{
    g_csInFlight = NULL;
    WakeAllConditionVariable(&g_csIdle);
}

static int CsRecipientCurrentFor(uint32_t kind, uint64_t world, HfsTarget target)
{
    int (*validTarget)(uint64_t, HfsTarget) = kind == HFNV_RECEIVER_KIND ? g_csNativeAreaRecipientValid :
        ((kind == HF_STATUS_BIND_HIT || kind == HF_STATUS_BIND_SPLASH ||
          kind == HF_STATUS_BIND_BEAM || kind == HF_STATUS_BIND_ARC || kind == HF_STATUS_BIND_SPRAY) && g_csSplashRecipientValid
        ? g_csSplashRecipientValid : g_csRecipientValid);
    if (g_csCheckingRecipient || !world || !target.entity || target.entity == UINT32_MAX || !target.incarnation || !validTarget) return 0;
    g_csCheckingRecipient = 1;
    int valid = validTarget(world, target) == 1;
    g_csCheckingRecipient = 0;
    return valid;
}

static uint32_t CsContactRecipientKind(const CsContact* c)
{
    return c->key.kind == HF_STATUS_BIND_NATIVE_AREA && HfnvOwned(c->field) ? HFNV_RECEIVER_KIND : c->key.kind;
}

static int CsContactCurrent(const CsContact* c)
{
    return CsOnGameThread() && CsRecipientCurrentFor(CsContactRecipientKind(c), c->world, c->target);
}

static HfsTarget CsEffectTarget(const CsEffect* e)
{
    return (HfsTarget){e->contact.recipient, e->contact.recipient_incarnation};
}

typedef struct CsAuthorScope { HfMod* previous; int wasInRule; } CsAuthorScope;
static CsAuthorScope CsEnterAuthor(HfMod* owner)
{
    CsAuthorScope saved = {g_callingMod, g_csInRule};
    g_callingMod = owner;
    g_csInRule = 1;
    return saved;
}
static void CsLeaveAuthor(CsAuthorScope saved)
{
    g_csInRule = saved.wasInRule;
    g_callingMod = saved.previous;
}

typedef struct CsBorrowedProfile
{
    HfMod* owner;
    const HfStatusContact* contact;
    CsContactProfile profile;
    CsPulse pulse;
} CsBorrowedProfile;

static _Thread_local CsBorrowedProfile g_csBorrowedProfile;

static int ApiStatusReceiverProfile(HfMod* mod,const HfStatusContact* contact,HfStatusReceiverProfile* out)
{
    const CsBorrowedProfile* view=&g_csBorrowedProfile;
    if (!mod || g_callingMod!=mod || view->owner!=mod || ModGone(mod) || !CsOnGameThread() ||
        !contact || contact!=view->contact || !out || out->size<sizeof *out || !view->profile.read) return 0;
    return view->profile.read(view->profile.scope,out);
}

static int ApiSelectNativeStatusPulse(HfMod* mod,const HfStatusContact* contact,const HfStatusNativePulse* request)
{
    CsBorrowedProfile* view=&g_csBorrowedProfile;
    if (!mod || g_callingMod!=mod || view->owner!=mod || ModGone(mod) || !CsOnGameThread() || !g_csNativePulseEmit ||
        !contact || contact!=view->contact || contact->kind!=HF_STATUS_BIND_NATIVE_AREA || view->pulse.field.incarnation ||
        !request || request->size<sizeof *request || request->overlap!=HF_STATUS_NATIVE_PULSE_FIRST ||
        !view->profile.stage) return 0;
    return view->profile.stage(view->profile.scope,mod,request,&view->pulse);
}

static int CsRunEligibility(const CsDecision* d,const HfStatusContact* contact,CsContactProfile profile,CsPulse* pulse)
{
    CsAuthorScope saved=CsEnterAuthor(d->owner);
    const CsBorrowedProfile previous=g_csBorrowedProfile;
    g_csBorrowedProfile=(CsBorrowedProfile){.owner=d->owner,.contact=contact,.profile=profile};
    const int allowed=d->eligible(d->owner,contact,d->user)==1;
    if (allowed) *pulse=g_csBorrowedProfile.pulse;
    g_csBorrowedProfile=previous;
    CsLeaveAuthor(saved);
    return allowed;
}

static void CsRunEnd(const CsEffect* effect, uint32_t reason, int valid)
{
    if (!effect->end) return;
    HfStatusEffectEnd event = {sizeof event, reason, valid != 0, 0, effect->contact, effect->token};
    CsAuthorScope saved = CsEnterAuthor(effect->owner);
    effect->end(effect->owner, &event, effect->user);
    CsLeaveAuthor(saved);
}

static void CsDropEffectInstanceLocked(const CsEffect* effect)
{
    for (uint32_t i = 0; i < g_cs.instanceCount; i++)
        if (g_cs.instances[i].id == effect->id && HfsSame(g_cs.instances[i].target, CsEffectTarget(effect)))
        {
            g_cs.instances[i] = g_cs.instances[--g_cs.instanceCount];
            return;
        }
}

/* Take the record before calling out. The lease keeps its owner alive while the catalogue lock is open. */
static CsEffect CsTakeEffectLocked(uint32_t index)
{
    CsEffect e = g_csEffects[index];
    g_csEffects[index] = g_csEffects[--g_csEffectCount];
    CsDropEffectInstanceLocked(&e);
    g_csInFlight = e.owner;
    return e;
}

static void CsEndAndRelease(const CsEffect* e, uint32_t reason, int valid)
{
    CsRunEnd(e, reason, valid);
    AcquireSRWLockExclusive(&g_csLock);
    CsReleaseLeaseLocked();
    ReleaseSRWLockExclusive(&g_csLock);
}

static uint32_t CsEffectTargetReason(const CsEffect* e, uint64_t world, int* valid)
{
    *valid = e->world == world && CsRecipientCurrentFor(e->recipientKind, world, CsEffectTarget(e));
    if (e->world != world) return HF_STATUS_END_WORLD_ENDED;
    return *valid ? 0 : HF_STATUS_END_TARGET_LOST;
}

static int CsEffectSnapshot(uint32_t index, CsEffect* e)
{
    AcquireSRWLockExclusive(&g_csLock);
    int ok = !g_csInFlight && index < g_csEffectCount;
    if (ok)
    {
        *e = g_csEffects[index];
        g_csInFlight = e->owner;
    }
    ReleaseSRWLockExclusive(&g_csLock);
    return ok;
}

static uint32_t CsEffectFinishSweep(uint32_t index, const CsEffect* e, uint32_t reason, double now)
{
    AcquireSRWLockExclusive(&g_csLock);
    if (index >= g_csEffectCount || g_csEffects[index].sequence != e->sequence)
    {
        CsReleaseLeaseLocked();
        ReleaseSRWLockExclusive(&g_csLock);
        return 0;
    }
    if (!reason && !HfsActive(&g_cs, CsEffectTarget(e), e->id, now)) reason = HF_STATUS_END_EXPIRED;
    if (reason) CsTakeEffectLocked(index);
    else CsReleaseLeaseLocked();
    ReleaseSRWLockExclusive(&g_csLock);
    return reason;
}

/* Advance on the existing update boundary, not inside a native hit/recipient callback.
 * Reserve the next due time before calling out; missed periods do not burst. */
static void CsEffectPulse(uint32_t index,const CsEffect* e,double now)
{
    if (!e->pulse.field.incarnation || now<e->pulse.next || !g_csNativePulseEmit) return;
    AcquireSRWLockExclusive(&g_csLock);
    const int due=index<g_csEffectCount && g_csEffects[index].sequence==e->sequence &&
        !ModGone(e->owner) && !g_csMetadata[e->id-1].retiring && HfsActive(&g_cs,CsEffectTarget(e),e->id,now);
    if (due) g_csEffects[index].pulse.next=e->pulse.next+.25*(floor((now-e->pulse.next)/.25)+1);
    ReleaseSRWLockExclusive(&g_csLock);
    if (!due) return;
    float carry=e->pulse.carry;
    g_csNativePulseEmit(e,now,&carry);
    AcquireSRWLockExclusive(&g_csLock);
    if (index<g_csEffectCount && g_csEffects[index].sequence==e->sequence) g_csEffects[index].pulse.carry=carry;
    ReleaseSRWLockExclusive(&g_csLock);
}

/* The adapter supplies the same current world and clock as contacts, even on quiet updates. */
static void CsEffectsSweep(uint64_t world,double now,int emit)
{
    if (!CsOnGameThread() || !CsLifecycleAllowed() || !isfinite(now) || now < 0) return;
    AcquireSRWLockExclusive(&g_csLock);
    if (g_csInstanceWorld != world)
    {
        g_cs.instanceCount = 0;
        g_csInstanceWorld = world;
    }
    ReleaseSRWLockExclusive(&g_csLock);
    CsEffect e;
    for (uint32_t index = 0; CsEffectSnapshot(index, &e);)
    {
        int valid = 0;
        uint32_t reason = CsEffectTargetReason(&e, world, &valid);
        if (emit && !reason) CsEffectPulse(index,&e,now);
        reason = CsEffectFinishSweep(index, &e, reason, now);
        if (!reason) index++;
        else CsEndAndRelease(&e, reason, valid);
    }
    AcquireSRWLockExclusive(&g_csLock);
    HfsExpire(&g_cs, now);
    ReleaseSRWLockExclusive(&g_csLock);
}

static inline void CsEffectsTick(uint64_t world,double now) { CsEffectsSweep(world,now,0); }

static HfsTarget CsActiveTargetLocked(uint64_t world, double now, uint32_t entity, uint32_t id)
{
    HfsTarget target = {0};
    if (world != g_csInstanceWorld || !HfsId(&g_cs, id)) return target;
    for (uint32_t i = 0; i < g_cs.instanceCount; i++)
    {
        const HfsInstance* entry = &g_cs.instances[i];
        if (entry->id != id || entry->target.entity != entity || entry->until <= now) continue;
        if (target.entity) return (HfsTarget){0};
        target = entry->target;
    }
    return target;
}

static int CsReadStatusClock(uint64_t* world, double* now)
{
    return g_csWorldClock && g_csWorldClock(world, now) == 1 && *world && isfinite(*now) && *now >= 0;
}

static int CsReadActiveStatus(uint64_t world, double now, HfsTarget target, uint32_t id, HfCustomStatusValue* out)
{
    AcquireSRWLockShared(&g_csLock);
    const HfsInstance* instance = world == g_csInstanceWorld && HfsId(&g_cs, id) ? HfsActive(&g_cs, target, id, now) : NULL;
    int found = instance != NULL;
    HfCustomStatusValue value = {out->size, 0, 0};
    if (found)
    {
        value.remaining = (float)(instance->until - now);
        value.strength = instance->strength;
    }
    ReleaseSRWLockShared(&g_csLock);
    if (found) *out = value;
    return found;
}

static inline int ApiCustomStatusActive(HfMod* mod, uint32_t entity, uint32_t id, HfCustomStatusValue* out)
{
    if (!mod || ModGone(mod) || mod->staging || !entity || entity == UINT32_MAX || !id || !out ||
        out->size < sizeof *out || !CsOnGameThread()) return 0;
    uint64_t world = 0;
    double now = 0;
    if (!CsReadStatusClock(&world, &now)) return 0;
    AcquireSRWLockShared(&g_csLock);
    const HfsTarget target = CsActiveTargetLocked(world, now, entity, id);
    ReleaseSRWLockShared(&g_csLock);
    if (!target.entity || (!CsRecipientCurrentFor(HF_STATUS_BIND_AREA, world, target) &&
        (!g_csSplashRecipientValid || !CsRecipientCurrentFor(HF_STATUS_BIND_HIT, world, target)) &&
        (!g_csNativeAreaRecipientValid || !CsRecipientCurrentFor(HFNV_RECEIVER_KIND, world, target)))) return 0;
    uint64_t rechecked = 0;
    double observed = 0;
    if (!CsReadStatusClock(&rechecked, &observed) || rechecked != world || observed < now) return 0;
    return CsReadActiveStatus(world, observed, target, id, out);
}

static void CsEffectsOnUpdate(int emit)
{
    uint64_t world=0;
    double now=0;
    /* A verified inactive sample is world 0 and still has to end the old effects. */
    if (CsOnGameThread() && g_csWorldClock && g_csWorldClock(&world,&now)==1) CsEffectsSweep(world,now,emit);
}

static inline void CsEffectsOnGameThread(void) { CsEffectsOnUpdate(0); }
static inline void CsEffectsAtNativeUpdate(void) { CsEffectsOnUpdate(1); }

/* A transaction must finish this on the captured game thread before committing a retiring owner generation. */
static inline int CsEndOwnerEffects(HfMod* owner)
{
    if (!owner || !CsLifecycleAllowed() || !CsOnGameThread()) return 0;
    for (;;)
    {
        AcquireSRWLockExclusive(&g_csLock);
        if (g_csInFlight) { ReleaseSRWLockExclusive(&g_csLock); return 0; }
        CsCloseOwnerLocked(owner);
        uint32_t i = 0;
        for (; i < g_csEffectCount && g_csEffects[i].owner != owner; i++) {}
        if (i == g_csEffectCount) { ReleaseSRWLockExclusive(&g_csLock); return 1; }
        CsEffect e = CsTakeEffectLocked(i);
        ReleaseSRWLockExclusive(&g_csLock);
        CsEndAndRelease(&e, HF_STATUS_END_OWNER_RETIRED, CsRecipientCurrentFor(e.recipientKind, e.world, CsEffectTarget(&e)));
    }
}

static int CsStartEffect(const CsDecision* d, const HfStatusContact* contact, uint64_t* token)
{
    CsAuthorScope saved = CsEnterAuthor(d->owner);
    int started = d->begin(d->owner, contact, d->user, token) == 1;
    CsLeaveAuthor(saved);
    return started;
}

typedef int (*CsContactGuard)(void*);

static int CsSamePulse(const CsPulse* a,const CsPulse* b)
{
    return HfnvSameField(a->field,b->field) && HfsSame(a->shooter,b->shooter) &&
        HfsSame(a->indirectOwner,b->indirectOwner) && a->generation==b->generation && a->peer==b->peer && a->source==b->source &&
        a->sourceBirth==b->sourceBirth && a->creditedPlayer==b->creditedPlayer && a->resource==b->resource &&
        a->damage==b->damage && a->unit==b->unit && a->group==b->group &&
        a->actorName==b->actorName && a->root==b->root && a->scale==b->scale;
}

static int CsPulseRefresh(const CsContact* c,const CsDecision* d,const CsPulse* pulse)
{
    for (uint32_t i=0;i<g_csEffectCount;++i)
    {
        const CsEffect* e=g_csEffects+i;
        if (e->id==d->layer.id && e->world==c->world && HfsSame(CsEffectTarget(e),c->target))
            return (!e->pulse.field.incarnation && !pulse->field.incarnation) || CsSamePulse(&e->pulse,pulse);
    }
    return !pulse->field.incarnation;
}

static int CsPlanEffectLocked(const CsContact* c,const CsDecision* d,const CsPulse* pulse,int* allowed)
{
    HfsExpire(&g_cs,c->now);
    *allowed=*allowed && CsDecisionCurrentLocked(c,d);
    if (!*allowed) return 0;
    if (HfsActive(&g_cs,c->target,d->layer.id,c->now))
    {
        *allowed=CsPulseRefresh(c,d,pulse);
        return 0;
    }
    const int begin=d->begin || pulse->field.incarnation;
    if (begin && (g_csEffectCount==HFS_INSTANCES || g_cs.instanceCount==HFS_INSTANCES || g_csEffectSequence==UINT64_MAX)) *allowed=0;
    return begin;
}

static int CsCommitContact(const CsContact* c,const CsDecision* d,const HfStatusContact* contact,int allowed,
    CsContactGuard guard,void* context,const CsPulse* pulse)
{
    AcquireSRWLockExclusive(&g_csLock);
    const int begin=CsPlanEffectLocked(c,d,pulse,&allowed);
    ReleaseSRWLockExclusive(&g_csLock);

    CsEffect effect={.owner=d->owner,.id=d->layer.id,.world=c->world,.contact=*contact,
        .recipientKind=CsContactRecipientKind(c),.end=d->end,.user=d->user,.pulse=*pulse};
    effect.pulse.next=c->now+.25;
    int started=begin && allowed && (!d->begin || CsStartEffect(d,contact,&effect.token));
    int valid = CsContactCurrent(c);
    const int sourceCurrent = !guard || guard(context) == 1;
    AcquireSRWLockExclusive(&g_csLock);
    int accepted = allowed && (!begin || started) && valid && sourceCurrent && CsDecisionCurrentLocked(c, d) &&
        HfsPulseAtStrength(&g_cs, &d->layer, c->target, contact->strength, c->now);
    if (accepted && started)
    {
        effect.sequence = ++g_csEffectSequence;
        g_csEffects[g_csEffectCount++] = effect;
    }
    if (!started || accepted) CsReleaseLeaseLocked();
    ReleaseSRWLockExclusive(&g_csLock);
    if (started && !accepted) CsEndAndRelease(&effect, HF_STATUS_END_CANCELLED, valid);
    return accepted;
}

static int CsContactWeightValid(const CsContact* c)
{
    return isfinite(c->weight) && c->weight > 0 &&
        (c->weight <= 1 || (c->captured && c->key.kind == HF_STATUS_BIND_SPLASH) ||
         (c->zeroNativeDepth && CsContactRecipientKind(c) == HFNV_RECEIVER_KIND));
}

static int CsApplyContactChecked(const CsContact* c, CsContactGuard guard, void* context)
{
    if ((c->captured && !c->captured->id) || !CsLifecycleAllowed() || !HfsKeyValid(c->key) || !isfinite(c->now) || c->now < 0 ||
        !CsContactWeightValid(c) || !CsContactCurrent(c) ||
        (guard && guard(context) != 1)) return 0;
    CsEffectsTick(c->world, c->now);
    if (guard && guard(context) != 1) return 0;
    CsDecision d = CsBeginDecision(c);
    if (!d.owner) return 0;
    HfStatusContact contact = {sizeof contact, c->key.kind, c->key.slot, c->target.entity, c->key.source, c->target.incarnation,
        d.layer.strength * c->weight, 0};
    CsPulse pulse={0};
    int allowed = isfinite(contact.strength) && (!d.begin || g_csEffectsReady) &&
        CsRunEligibility(&d,&contact,c->profile,&pulse) && CsContactCurrent(c) &&
        (!guard || guard(context) == 1);
    return CsCommitContact(c,&d,&contact,allowed,guard,context,&pulse);
}

static inline int CsApplyContact(const CsContact* c)
{
    return CsApplyContactChecked(c, NULL, NULL);
}

/* Native adapters are intentionally not installed by this layer. Receipt inputs are owned by the engine, not mods. */
static inline int CsDispatchHit(HfsHitTrace* pending, const HfsHitReceipt* receipt, uint64_t world, double now)
{
    if (!CsOnGameThread() || !HfsTakeHitReceipt(pending, receipt, world)) return 0;
    return CsApplyContact(&(CsContact){pending->key, pending->target, {0}, world, now, 1});
}

/* A contact proves one physical delivery, even when a mod configured more than one status slot. */
static inline unsigned CsDispatchMatchedHealth(HfqBatch* batch, const HfqObservation* observation, double now)
{
    HfsHitReceipt receipt;
    if (!CsOnGameThread() || !HfqConsume(batch, observation, &receipt)) return 0;
    unsigned slots = 0;
    for (unsigned slot = 0; slot < 4; slot++)
    {
        receipt.trace.key.slot = slot;
        HfsHitTrace pending = receipt.trace;
        if (CsDispatchHit(&pending, &receipt, observation->world, now)) slots |= 1u << slot;
    }
    return slots;
}

static inline int CsDispatchArea(HfsFieldKey field, HfsTarget target, int admitted, float weight, double now)
{
    if (!CsOnGameThread() || admitted != 1) return 0;
    AcquireSRWLockShared(&g_csLock);
    const HfsArea* area = HfsAreaOf(&g_cs, field);
    uint64_t source = area ? area->source : 0;
    ReleaseSRWLockShared(&g_csLock);
    if (!source) return 0;
    int applied = 0;
    for (uint32_t slot = 0; slot < 4; slot++)
    {
        HfsKey key = {HF_STATUS_BIND_AREA, source, slot};
        applied |= CsApplyContact(&(CsContact){key, target, field, field.world, now, weight});
    }
    return applied;
}

#include "native_status_volume.c"
