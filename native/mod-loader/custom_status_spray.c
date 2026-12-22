// SPDX-License-Identifier: GPL-3.0-or-later
/* The spray manager passes the emitting weapon entity to InitHitInfo in both its immediate and accumulated paths.
 * Its stock accumulation count is already consumed in ProduceDamage; one admitted native pulse is one custom contact. */
#include "custom_status_direct.h"

#define HFSP_IMMEDIATE 0x680CBBu
#define HFSP_ACCUMULATED 0x680F7Cu
#define HFSP_SLOTS 127u /* maximum in the stock component-315 growth rules */
#define HFSP_QUEUE 4096u

typedef struct CsSpIndex { uint64_t resource; uint32_t record, flags; } CsSpIndex;
typedef struct CsSpEntry { uint64_t resource; HfhdSource source; } CsSpEntry;
typedef struct CsSpPulse
{
    uint64_t resource, world;
    HfsTarget target;
    HfhdSource source;
    CsSlotSnapshot slots;
} CsSpPulse;

static CsSpEntry g_csSpSources[HFSP_SLOTS];
static CsSpPulse g_csSpPulses[HFSP_QUEUE];
static uint64_t g_csSpSerial;
static uintptr_t g_csSpTable;
static uint32_t g_csSpSlots, g_csSpCount;
static int g_csSpAttempted, g_csSpDraining, g_csSpOverflow;
static volatile LONG g_csSpLive;
static CsBlastStatusProduceFn g_csSpOriginal;

static HfMod* CsSpOwner(uint64_t key, int* registered)
{
    *registered = 0;
    for (int i = 0; i < g_weaponCount; ++i)
    {
        const Weapon* w = &g_weapons[i];
        if (w->entity == key)
        {
            *registered = 1;
            if (w->state == 1 && !w->tomb && w->mod && !ModGone(w->mod)) return w->mod;
        }
    }
    return NULL;
}

static uintptr_t CsSpTable(void)
{
    return (uintptr_t)StatePointer(EntityState(), REG_TABLES + 8 * REG_SPRAY_WEAPON);
}

static uint32_t CsSpRecords(uintptr_t table, uint32_t slots)
{
    uint32_t component = 0, bytes = 0;
    if (!table || !slots || slots > HFSP_SLOTS || SafeRead(table-32,&component,4) || component != REG_SPRAY_WEAPON ||
        SafeRead(table-12,&bytes,4) || bytes < slots*16) return 0;
    OwnedTable* own = OwnedTableOf(REG_SPRAY_WEAPON,(uint8_t*)table);
    if (own) return own->stride == REG_SPRAY_WEAPON_STRIDE && own->next <= own->end ? own->next : 0;
    return RecordsFit(24, REG_SPRAY_WEAPON_STRIDE, bytes - slots*16) ? 24 : 0;
}

static CsSpEntry CsSpScanSlot(uintptr_t table, uint32_t slots, uint32_t records, uint32_t i)
{
    CsSpIndex x = {0};
    if (i >= slots || SafeRead(table + (uintptr_t)i * sizeof x,&x,sizeof x) || !x.resource || x.flags || x.record >= records)
        return (CsSpEntry){0};
    int registered = 0;
    HfMod* owner = CsSpOwner(x.resource,&registered);
    if (registered && !owner) return (CsSpEntry){0};
    const uintptr_t row = table + (uintptr_t)slots*16 + (uintptr_t)x.record*REG_SPRAY_WEAPON_STRIDE;
    const CsSpEntry prev = g_csSpSources[i];
    const HfhdSource old = prev.resource == x.resource ? prev.source : (HfhdSource){0};
    return (CsSpEntry){x.resource,HfhdRefresh(old,row,owner,&g_csSpSerial)};
}

/* Materialize a read-only catalogue by the entity map's full key, even when two keys share one component record. */
static void CsSprayStatusRefresh(void)
{
    if (!InterlockedCompareExchange(&g_csSpLive,0,0)) return;
    const uintptr_t table = CsSpTable();
    const uint32_t slots = SlotsOf(REG_SPRAY_WEAPON), records = CsSpRecords(table,slots);
    AcquireSRWLockExclusive(&g_csLock);
    g_csSpTable = records ? table : 0;
    g_csSpSlots = records ? slots : 0;
    for (uint32_t i = 0; i < HFSP_SLOTS; ++i)
        g_csSpSources[i] = CsSpScanSlot(table,g_csSpSlots,records,i);
    ReleaseSRWLockExclusive(&g_csLock);
}

static HfhdSource CsSpSourceLocked(uint64_t resource)
{
    if (!resource || !g_csSpTable || !g_csSpSlots || CsSpTable() != g_csSpTable) return (HfhdSource){0};
    uint32_t at = (uint32_t)(resource % g_csSpSlots);
    for (uint32_t i = 0; i < g_csSpSlots; ++i)
    {
        CsSpIndex x = {0};
        if (SafeRead(g_csSpTable + (uintptr_t)at*sizeof x,&x,sizeof x) || !x.resource) break;
        if (x.resource == resource)
        {
            const CsSpEntry e = g_csSpSources[at];
            const uintptr_t row = g_csSpTable + (uintptr_t)g_csSpSlots*16 + (uintptr_t)x.record*REG_SPRAY_WEAPON_STRIDE;
            uint32_t damage = 0;
            if (!x.flags && e.resource == resource && e.source.row == row && (!e.source.owner || !ModGone(e.source.owner)) &&
                !SafeRead(row + REG_SPRAY_DAMAGE_AT,&damage,4) && damage && DamageUsable(damage))
                return e.source;
            break;
        }
        at = at + 1 == g_csSpSlots ? 0 : at+1;
    }
    return (HfhdSource){0};
}

static uint64_t CsSpGeneration(const HfMod* mod, HfsKey key)
{
    if (!mod || key.kind != HF_STATUS_BIND_SPRAY || !InterlockedCompareExchange(&g_csSpLive,0,0)) return 0;
    HfhdSource s = CsSpSourceLocked(key.source);
    return !s.owner || s.owner == mod || ModRank(mod) == RANK_EDITOR ? s.generation : 0;
}

static int CsSpStagedWeapon(const HfMod* mod, uint64_t key)
{
    for (int i = 0; i < g_weaponCount; ++i)
        if (g_weapons[i].entity == key && g_weapons[i].mod == mod && !g_weapons[i].tomb && g_weapons[i].state == 0)
            return 1;
    return 0;
}

static int CsSpCanDefine(const HfMod* mod, uint64_t key)
{
    if (!mod || !key || !InterlockedCompareExchange(&g_csBlastEnabled,0,0)) return 0;
    int registered = 0;
    HfMod* owner = CsSpOwner(key,&registered);
    if (registered) return owner ? owner == mod && CsSpSourceLocked(key).generation : CsSpStagedWeapon(mod,key);
    if (g_csSpSlots) return CsSpSourceLocked(key).generation != 0;
    /* Boot declarations can identify a stock entity before the component table is installed.
     * A declaration alone never makes a non-spray source ready or dispatchable. */
    for (size_t i = 0; i < sizeof kSdkContent / sizeof kSdkContent[0]; ++i)
        if (kSdkContent[i].kind == HF_KIND_ENTITY && kSdkContent[i].id == key) return 1;
    return 0;
}

static int CsSpCapture(uint8_t* hit, CsSpPulse* p)
{
    uint32_t weapon = 0, entity = 0;
    double now;
    if (!hit || !CsReadStatusClock(&p->world,&now) || SafeRead((uintptr_t)hit+0x80,&weapon,4) ||
        !weapon || weapon == UINT32_MAX || !EvpAlive(weapon) || !(p->resource = EvpEntityResource(g_eventsGame,weapon,NULL)) ||
        SafeRead((uintptr_t)hit+0x20,&entity,4) || !CsBlastStatusRecipientOf(p->world,entity,&p->target)) return 0;
    AcquireSRWLockShared(&g_csLock);
    p->source = CsSpSourceLocked(p->resource);
    ReleaseSRWLockShared(&g_csLock);
    p->slots = CsSnapshot(HF_STATUS_BIND_SPRAY,p->resource,p->source.generation);
    return p->slots.replaceMask != 0;
}

static void CsSpProduce(uint64_t combat, float* values, uint8_t* hit, uint32_t stock)
{
    CsSpPulse p = {0};
    if (!InterlockedCompareExchange(&g_csSpLive,0,0) || !CsOnGameThread() || !CsLifecycleAllowed() ||
        g_csStatusWitness || g_csSpDraining || !CsSpCapture(hit,&p))
    {
        g_csSpOriginal(combat,values,hit,stock);
        return;
    }
    CsStatusWitness witness = {.hit=hit,.slots=&p.slots,.scale=1,.world=p.world,
        .recipient=CsBlastStatusRecipientOf};
    g_csStatusWitness = &witness;
    g_csSpOriginal(combat,values,hit,stock);
    g_csStatusWitness = NULL;
    CsRestoreWitness(&witness);
    if (CsSlotsHaveNamed(&p.slots) && CsWitnessMatches(&witness,p.target))
    {
        if (g_csSpOverflow || g_csSpCount == HFSP_QUEUE) g_csSpOverflow = 1;
        else g_csSpPulses[g_csSpCount++] = p;
    }
}

static int CsSpCurrent(void* context)
{
    const CsSpPulse* p = context;
    uint64_t world = 0;
    double now;
    if (!CsReadStatusClock(&world,&now) || world != p->world) return 0;
    AcquireSRWLockShared(&g_csLock);
    int same = HfhdSame(p->source,CsSpSourceLocked(p->resource));
    ReleaseSRWLockShared(&g_csLock);
    return same;
}

static void CsSpDrain(void)
{
    if (g_csSpDraining) return;
    g_csSpDraining = 1;
    for (unsigned i = 0; !g_csSpOverflow && i < g_csSpCount; ++i)
    {
        const CsSpPulse* p = &g_csSpPulses[i];
        uint64_t world = 0;
        double now;
        if (!CsReadStatusClock(&world,&now) || world != p->world) continue;
        for (unsigned s = 0; s < 4; ++s)
            if (p->slots.named[s].id)
            {
                const CsContact c = {{HF_STATUS_BIND_SPRAY,p->resource,s},p->target,{0},world,now,1.f,&p->slots.named[s],p->source.generation};
                (void)CsApplyContactChecked(&c,CsSpCurrent,(void*)p);
            }
    }
    g_csSpCount = g_csSpOverflow = g_csSpDraining = 0;
}

typedef struct CsSpPin { uint32_t site; uint8_t size, bytes[40]; } CsSpPin;
static const CsSpPin kCsSpPins[] = {
    {0x680CBBu,5,{0xe8,0x70,0xd0,0xc1,0x00}},
    {0x680F7Cu,5,{0xe8,0xaf,0xcd,0xc1,0x00}},
    {0x680AB0u,29,{0x8b,0x58,0x08,0xe8,0xd8,0xbb,0xc1,0x00,0x44,0x8b,0xcf,0x48,0x89,0x44,0x24,0x20,0x44,0x8b,0xc3,0x48,0x8d,0x54,0x24,0x50,0xe8,0x43,0x07,0xc2,0x00}},
    {0x680D7Fu,39,{0x8b,0x5a,0x08,0x48,0x8b,0x50,0x10,0xff,0xd2,0x8b,0xd6,0x8b,0xf8,0xe8,0xff,0xb8,0xc1,0x00,0x44,0x8b,0xce,0x48,0x89,0x44,0x24,0x20,0x44,0x8b,0xc3,0x48,0x8d,0x54,0x24,0x50,0xe8,0x6a,0x04,0xc2,0x00}},
    {0x12A133Eu,10,{0x41,0x89,0x3f,0x49,0x8b,0xc7,0x41,0x89,0x5f,0x04}},
    {0x12A16A4u,26,{0x41,0x89,0x46,0x20,0x41,0xc7,0x46,0x6c,0x02,0x00,0x00,0x00,0x66,0x45,0x89,0x7e,0x77,0x8b,0x01,0x41,0x89,0x86,0x80,0x00,0x00,0x00}},
    {0x680B07u,9,{0x8b,0x83,0xc8,0x00,0x00,0x00,0x89,0x45,0xcc}},
    {0x680DD4u,7,{0x41,0x8b,0x95,0xc8,0x00,0x00,0x00}},
    {0x680C91u,21,{0xf3,0x0f,0x10,0x85,0x10,0x01,0x00,0x00,0x0f,0x2f,0xc6,0x0f,0x28,0xb4,0x24,0x40,0x02,0x00,0x00,0x76,0x1a}},
    {0x680F43u,24,{0x43,0x8b,0x84,0xe6,0xd8,0x00,0x00,0x00,0x4c,0x8d,0x45,0xb0,0xf3,0x0f,0x10,0x8d,0xd0,0x00,0x00,0x00,0x48,0x8d,0x95,0xd0}},
};

static int CsSpInstall(void)
{
    const GameFunction* descriptor = &kBhvFunctions[F_DESCRIPTOR];
    if (g_csSpAttempted || strcmp(g_build,"25480438") || !CsSpTable() ||
        !PinMatches(g_eventsGame + descriptor->rva,descriptor->pin,sizeof descriptor->pin)) return 0;
    for (size_t i = 0; i < sizeof kCsSpPins / sizeof kCsSpPins[0]; ++i)
        if (!PinMatches(g_eventsGame + kCsSpPins[i].site,kCsSpPins[i].bytes,kCsSpPins[i].size)) return 0;
    g_csSpAttempted = 1;
    if (!CsStatusAdmissionInstall(g_eventsGame)) return 0;
    g_csSpOriginal = (CsBlastStatusProduceFn)(g_eventsGame + HFBS_PRODUCE);
    for (unsigned i = 0; i < 2; ++i)
        if (!CsStatusAttachCall(g_eventsGame,g_eventsGame + kCsSpPins[i].site,kCsSpPins[i].bytes,
            (uintptr_t)CsSpProduce,NULL,0)) return 0;
    InterlockedExchange(&g_csSpLive,1);
    CsSprayStatusRefresh();
    AcquireSRWLockExclusive(&g_csLock);
    g_csEffectsReady = 1;
    ReleaseSRWLockExclusive(&g_csLock);
    Deliver(HF_EVENT_MODS_CHANGED);

    return 1;
}

static void CsSprayStatusTick(void)
{
    if (!g_eventsGame || !CsOnGameThread() || !CsLifecycleAllowed() || !g_fired[HF_EVENT_ENTITIES_READY] ||
        !InterlockedCompareExchange(&g_csBlastEnabled,0,0) || !InterlockedCompareExchange(&g_csAreaNativeSpawns,0,0)) return;
    if (!InterlockedCompareExchange(&g_csSpLive,0,0) && !CsSpInstall()) return;
    if (CsSpTable() != g_csSpTable) CsSprayStatusRefresh();
    CsSpDrain();
}
