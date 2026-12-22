/* Only the explicitly verified mixed-contact adapters use the private native pairs. */
static int CsExclusiveKind(uint32_t kind)
{
    return kind <= HF_STATUS_BIND_SPRAY && (g_csExclusiveMask & (1u << kind)) != 0;
}

static CsSavedSlot* CsSavedSlotLocked(HfsKey key)
{
    for (uint32_t i = 0; i < g_csSlotCount; ++i)
        if (CsSameKey(g_csSlots[i].key, key)) return &g_csSlots[i];
    return NULL;
}

static HfStatusSlotChoice CsChoiceFromLayer(const HfsLayer* layer)
{
    HfStatusSlotChoice choice = {.size = sizeof choice};
    if (layer && layer->id && layer->id <= CS_METADATA_MAX)
    {
        choice.kind = HF_STATUS_SLOT_CUSTOM;
        choice.strength = layer->strength;
        memcpy(choice.name, g_csMetadata[layer->id - 1].name, sizeof choice.name);
    }
    return choice;
}

typedef struct CsResolvedSlot
{
    HfStatusSlotChoice choice;
    HfsLayer layer;
    int overridden;
} CsResolvedSlot;

static HfsLayer CsSlotNamedLocked(const CsSavedSlot* saved)
{
    const HfsDefinition* def = HfsDefinitionOf(&g_cs, saved->choice.name);
    if (!def || !CsDefinitionSelectableLocked(def->id)) return kCsNoChoice;
    return (HfsLayer){saved->editor, def->id, saved->choice.strength};
}

static CsResolvedSlot CsResolveSlotLocked(HfsKey key, uint64_t generation)
{
    const CsSavedSlot* saved = CsSavedSlotLocked(key);
    if (saved && saved->generation == generation && !ModGone(saved->editor))
    {
        if (saved->choice.kind == HF_STATUS_SLOT_CUSTOM)
            return (CsResolvedSlot){saved->choice,CsSlotNamedLocked(saved),1};
        return (CsResolvedSlot){saved->choice,kCsNoChoice,1};
    }
    const HfsBinding* b = HfsBindingOf(&g_cs,key);
    const HfsLayer* effective = !b ? NULL : b->editor.owner ? &b->editor : b->author.owner ? &b->author : NULL;
    return (CsResolvedSlot){CsChoiceFromLayer(effective), effective ? *effective : kCsNoChoice, b && b->editor.owner};
}

/* Keep old named readers honest without changing the standalone area ABI. */
static int CsReadMixedNamedLocked(HfMod* mod,HfsKey key,HfStatusBindingValue* value)
{
    if (!CsExclusiveKind(key.kind) || ModGone(mod) || mod->staging || !g_csReadyGeneration) return 0;
    const uint64_t generation = g_csReadyGeneration(mod,key);
    if (!generation) return 0;
    const CsResolvedSlot resolved = CsResolveSlotLocked(key,generation);
    if (resolved.overridden) value->flags |= HF_STATUS_BIND_OVERRIDDEN;
    if (resolved.choice.kind == HF_STATUS_SLOT_CUSTOM)
    {
        if (CsDefinitionSelectableLocked(resolved.layer.id))
            CsChoice(&resolved.layer,value->current,&value->current_strength);
        else
        {
            value->flags |= HF_STATUS_BIND_UNAVAILABLE;
            memcpy(value->unavailable,resolved.choice.name,sizeof value->unavailable);
        }
    }
    CsChoice(HfsRead(&g_cs,key,1),value->base,&value->base_strength);
    if (ModRank(mod) == RANK_EDITOR) value->source_generation = generation;
    return 1;
}

static uint64_t CsSlotGenerationLocked(HfMod* mod, HfsKey key)
{
    if (ModGone(mod) || mod->staging || ModRank(mod) != RANK_EDITOR || !g_csReadyGeneration || !CsExclusiveKind(key.kind)) return 0;
    HfStatusSlotChoice stock;
    if (key.kind==HF_STATUS_BIND_NATIVE_AREA && (!g_csNativeStockChoice || !g_csNativeStockChoice(key,&stock))) return 0;
    return g_csReadyGeneration(mod,key);
}

static int ApiGetStatusSlot(HfMod* mod, const HfStatusBindingTarget* target, HfStatusSlotValue* out)
{
    HfsKey key;
    if (!mod || !out || out->size < sizeof *out || !CsKey(target,&key)) return 0;
    HfStatusSlotValue value = {.size = sizeof value, .current = {.size = sizeof value.current}, .base = {.size = sizeof value.base}};
    AcquireSRWLockShared(&g_csLock);
    value.source_generation = CsSlotGenerationLocked(mod,key);
    if (value.source_generation)
    {
        const CsResolvedSlot resolved = CsResolveSlotLocked(key,value.source_generation);
        value.current = resolved.choice;
        value.base = CsChoiceFromLayer(HfsRead(&g_cs,key,1));
        HfStatusSlotChoice stock;
        if (key.kind==HF_STATUS_BIND_NATIVE_AREA && g_csNativeStockChoice && g_csNativeStockChoice(key,&stock))
        {
            if (value.current.kind==HF_STATUS_SLOT_INHERIT) value.current=stock;
            if (value.base.kind==HF_STATUS_SLOT_INHERIT) value.base=stock;
        }
        value.flags = HF_STATUS_BIND_READY | (resolved.overridden ? HF_STATUS_BIND_OVERRIDDEN : 0);
        if (value.current.kind == HF_STATUS_SLOT_CUSTOM && !CsDefinitionSelectableLocked(resolved.layer.id))
            value.flags |= HF_STATUS_BIND_UNAVAILABLE;
    }
    ReleaseSRWLockShared(&g_csLock);
    *out = value;
    return 1;
}

static int CsQualifiedChoice(const char name[HFS_NAME])
{
    const char* end = memchr(name,0,HFS_NAME);
    if (!end) return 0;
    const char* split = memchr(name,':',(size_t)(end-name));
    if (!split || split == name || split+1 == end) return 0;
    char owner[HFS_NAME];
    const size_t count = (size_t)(split-name);
    memcpy(owner,name,count);
    owner[count] = 0;
    return HfsPart(owner) && HfsPart(split+1);
}

static int CsTypedChoiceValid(const HfStatusSlotChoice* choice, uint32_t definition, uint32_t options)
{
    if (!choice || choice->size < sizeof *choice || choice->reserved || options > HF_STATUS_SLOT_REPLAY) return 0;
    if (choice->kind <= HF_STATUS_SLOT_EMPTY) return !definition && !choice->stock_id && !choice->name[0] && choice->strength == 0;
    if (!isfinite(choice->strength)) return 0;
    if (choice->kind == HF_STATUS_SLOT_STOCK)
        return !definition && !choice->name[0] && choice->stock_id && g_csStockIdOk && g_csStockIdOk(choice->stock_id);
    if (choice->kind != HF_STATUS_SLOT_CUSTOM || choice->strength <= 0 || choice->strength > 1000 ||
        choice->stock_id || !CsQualifiedChoice(choice->name)) return 0;
    const HfsDefinition* def = HfsDefinitionOf(&g_cs,choice->name);
    if (!def) return !definition && options == HF_STATUS_SLOT_REPLAY;
    return definition == def->id && CsDefinitionSelectableLocked(definition);
}

static int CsFieldChoiceValid(HfsKey key,const HfStatusSlotChoice* choice)
{
    return key.kind!=HF_STATUS_BIND_NATIVE_AREA || choice->kind!=HF_STATUS_SLOT_STOCK ||
        (choice->stock_id<128u && choice->strength>=0.f && choice->strength<=1000.f &&
         floorf(choice->strength)==choice->strength);
}

static uint64_t CsPrepareSlotLocked(HfMod* mod, HfsKey key, const HfStatusSlotChoice* choice,
    uint64_t generation, uint32_t definition, uint32_t options)
{
    if (CsSlotGenerationLocked(mod,key) != generation || g_csNamedSaveSequence == UINT64_MAX ||
        (g_csNamedSave.editor && !g_csNamedSave.cancelled) || (g_csSlotSave.editor && !g_csSlotSave.cancelled) ||
        !CsTypedChoiceValid(choice,definition,options) || !CsFieldChoiceValid(key,choice)) return 0;
    const CsSavedSlot* slot = CsSavedSlotLocked(key);
    if (slot ? slot->editor != mod : choice->kind != HF_STATUS_SLOT_INHERIT && g_csSlotCount == HFS_BINDINGS) return 0;
    const HfsBinding* b = HfsBindingOf(&g_cs,key);
    if (choice->kind == HF_STATUS_SLOT_INHERIT && b && b->editor.owner && b->editor.owner != mod) return 0;
    const uint64_t receipt = ++g_csNamedSaveSequence;
    g_csSlotSave = (CsSlotSave){mod,key,b ? b->editor : kCsNoChoice,b ? b->author : kCsNoChoice,*choice,
        receipt,generation,definition,GetCurrentThreadId(),0};
    g_csSlotSave.next.size = sizeof g_csSlotSave.next;
    return receipt;
}

static uint64_t ApiPrepareStatusSlot(HfMod* mod, const HfStatusBindingTarget* target, const HfStatusSlotChoice* choice,
    uint64_t generation,uint32_t definition,uint32_t options)
{
    HfsKey key;
    if (!mod || !generation || !CsKey(target,&key)) return 0;
    AcquireSRWLockExclusive(&g_csLock);
    uint64_t receipt = CsPrepareSlotLocked(mod,key,choice,generation,definition,options);
    ReleaseSRWLockExclusive(&g_csLock);
    return receipt;
}

static int CsCommitSlotLocked(HfMod* mod, const CsSlotSave* save)
{
    const HfsBinding* b = HfsBindingOf(&g_cs,save->key);
    if (save->cancelled || CsSlotGenerationLocked(mod,save->key) != save->generation ||
        !CsSameLayer(b ? b->editor : kCsNoChoice,save->oldEditor) || !CsSameLayer(b ? b->author : kCsNoChoice,save->oldAuthor) ||
        !CsTypedChoiceValid(&save->next,save->definition,HF_STATUS_SLOT_REPLAY)) return 0;
    CsSavedSlot* slot = CsSavedSlotLocked(save->key);
    if (save->next.kind == HF_STATUS_SLOT_INHERIT)
    {
        if (!HfsUnbind(&g_cs,save->key,mod,1)) return 0;
        if (slot) *slot = g_csSlots[--g_csSlotCount];
        return 1;
    }
    if (!slot) slot = &g_csSlots[g_csSlotCount++];
    *slot = (CsSavedSlot){save->key,mod,save->generation,save->next};
    if (save->key.kind==HF_STATUS_BIND_NATIVE_AREA && save->next.kind==HF_STATUS_SLOT_CUSTOM && g_csWantNativeCredit)
        g_csWantNativeCredit();
    return 1;
}

static uint32_t CsFinishSlotLocked(HfMod* mod,uint64_t receipt,int saved)
{
    const CsSlotSave pending = g_csSlotSave;
    if (pending.editor != mod || pending.receipt != receipt || pending.thread != GetCurrentThreadId()) return HF_STATUS_SAVE_INVALID;
    g_csSlotSave = (CsSlotSave){0};
    if (!saved) return HF_STATUS_SAVE_CANCELLED;
    return CsCommitSlotLocked(mod,&pending) ? HF_STATUS_SAVE_COMMITTED : HF_STATUS_SAVE_STALE;
}

#include "custom_status_slot_pairs.h"

static void CsSnapshotSlot(CsSlotSnapshot* snap, HfsKey key, uint64_t generation)
{
    const CsResolvedSlot resolved = CsResolveSlotLocked(key,generation);
    if (resolved.choice.kind == HF_STATUS_SLOT_INHERIT) return;
    snap->replaceMask |= 1u << key.slot;
    if (resolved.choice.kind == HF_STATUS_SLOT_STOCK)
        snap->stock[key.slot] = (CsNativePair){resolved.choice.stock_id,resolved.choice.strength};
    else if (resolved.choice.kind == HF_STATUS_SLOT_CUSTOM)
        snap->named[key.slot] = resolved.layer;
}

static CsSlotSnapshot CsSnapshot(uint32_t kind,uint64_t source,uint64_t generation)
{
    CsSlotSnapshot snap = {0};
    if (!source || !generation || !CsExclusiveKind(kind)) return snap;
    AcquireSRWLockShared(&g_csLock);
    for (uint32_t slot = 0; slot < 4; ++slot) CsSnapshotSlot(&snap,(HfsKey){kind,source,slot},generation);
    ReleaseSRWLockShared(&g_csLock);
    return snap;
}
