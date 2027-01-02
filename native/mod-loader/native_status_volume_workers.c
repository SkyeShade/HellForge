// SPDX-License-Identifier: GPL-3.0-or-later
#include "native_status_volume_sites.h"

#define HFNS_QUERY 0x013CE680u
#define HFNS_WORKER 0x013CF3E0u
#define HFNS_STANDALONE_JOIN 0x013CF5E0u
#define HFNS_RECEIVERS 0x03326620u
#define HFNS_QUEUE_COUNT 0x13109cu
#define HFNS_QUEUE 0x1310a0u
#define HFNS_JOB_ROWS 0x134ca0u
#define HFNS_QUEUE_CAP 384u
#define HFNS_MAP_CAP 4096u

typedef struct CsNsQueueRow
{
    uintptr_t output;
    float point[3], radius;
    uint64_t mask[2];
} CsNsQueueRow;

typedef struct CsNsJobRow
{
    uintptr_t manager;
    uint32_t first, end, done, unused;
} CsNsJobRow;

_Static_assert(sizeof(CsNsQueueRow) == 40 && offsetof(CsNsQueueRow,mask) == 24, "stock volume queue");
_Static_assert(sizeof(CsNsJobRow) == 24, "stock volume jobs");

typedef enum CsNsReceiptState { HFNS_EMPTY, HFNS_STAGED, HFNS_WRITING, HFNS_DONE, HFNS_DUPLICATE } CsNsReceiptState;
typedef struct CsNsQueryCell
{
    HfnvQuery receipt;
    volatile LONG state, repeated;
} CsNsQueryCell;

typedef struct CsNsBatch
{
    HfnvFrame snapshot;
    CsNsQueryCell queries[HFNS_QUEUE_CAP];
    HfnvReceiverEntry map[HFNS_MAP_CAP];
    uint32_t receiverByIndex[HFNS_QUEUE_CAP];
    uintptr_t manager, receiverManager;
    uint32_t count;
    volatile LONG published;
} CsNsBatch;

typedef uint8_t (*CsNsQueryFn)(uintptr_t manager, uintptr_t output, const float* point, float radius,
    const uint64_t* mask, uint16_t* scratch);
typedef void (*CsNsJoinNoArgsFn)(void);
typedef int (*CsNsTargetFn)(uint64_t, uint32_t, HfsTarget*);
static CsNsQueryFn g_csNsQueryNext;
static AqRunJobFn g_csNsKickNext;
static AqJoinFn g_csNsJoinNext;
static CsNsJoinNoArgsFn g_csNsStandaloneNext;
static CsNsTargetFn g_csNsTargetOf;
static CsNsBatch g_csNsBatch;
typedef struct CsNsWorker
{
    const HfnvFrame* frame;
    HfnvQuery* query;
    uintptr_t manager, zeroRow;
} CsNsWorker;
static _Thread_local CsNsWorker* g_csNsWorker;
static volatile LONG g_csNsWorkerLive;

static void CsNsStockShapePassed(uintptr_t manager, uintptr_t output, uintptr_t row, float weight)
{
    const CsNsWorker* w = g_csNsWorker;
    if (!w || w->manager != manager || w->query->output != output || row % 80u ||
        row / 80u >= HFNS_POOL_LIMIT) return;
    /* A native depth multiplier can exceed one. Malformed zero-only geometry
     * still must not invalidate unrelated receipts for this receiver. */
    const int zero = w->zeroRow && w->zeroRow - 1 == row;
    if (zero && (!isfinite(weight) || weight <= 0)) return;
    uint32_t serial;
    if (SafeRead(manager + HFNS_FIELDS + row + 0x18u,&serial,sizeof serial))
    {
        if (!zero) w->query->failed = 1;
        return;
    }
    HfnvAccepted(w->frame,w->query,output,serial,weight,zero);
}

/* Only the original mask-miss branch calls this. Nonzero stock masks that miss
 * the receiver, unknown fields, and unrelated/nested jobs still take the stock skip. */
static int CsNsAllowZeroMaskCandidate(uintptr_t manager, uintptr_t output, uintptr_t row)
{
    CsNsWorker* w = g_csNsWorker;
    if (!w || w->manager != manager || w->query->output != output) return 0;
    w->zeroRow = 0;
    if (!w->frame->zeroCount || w->query->failed || row % 80u || row / 80u >= HFNS_POOL_LIMIT) return 0;
    const uintptr_t field = manager + HFNS_FIELDS + row;
    uint32_t serial;
    uint64_t mask[2];
    if (SafeRead(field + 0x18u,&serial,sizeof serial) || !HfnvZeroKnown(w->frame,serial) ||
        SafeRead(field + 8u,mask,sizeof mask) || !CsNsZeroField(field,mask)) return 0;
    w->zeroRow = row + 1;
    return 1;
}

/* Gate and both writes run synchronously on the same row in this worker query.
 * Row zero is valid; zeroRow uses zero exclusively to mean no admitted row. */
static int CsNsSkipZeroMetadata(uintptr_t manager, uintptr_t output, uintptr_t row)
{
    const CsNsWorker* w = g_csNsWorker;
    return w && w->manager == manager && w->query->output == output &&
        w->zeroRow && w->zeroRow - 1 == row;
}

static CsNsQueryCell* CsNsWorkerCell(uintptr_t manager, uintptr_t output, const uint64_t* mask)
{
    CsNsBatch* b = &g_csNsBatch;
    if (InterlockedCompareExchange(&g_csNsWorkerLive,0,0) != 1 ||
        InterlockedCompareExchange(&b->published,0,0) != 1 || manager != b->manager || !mask) return NULL;
    const uintptr_t first = manager + HFNS_QUEUE + offsetof(CsNsQueueRow,mask), at = (uintptr_t)mask;
    if (at < first || (at - first) % sizeof(CsNsQueueRow) != 0) return NULL;
    const uintptr_t i = (at - first) / sizeof(CsNsQueueRow);
    if (i >= b->count || b->queries[i].receipt.output != output) return NULL;
    CsNsQueryCell* cell = &b->queries[i];
    const LONG old = InterlockedCompareExchange(&cell->state,HFNS_WRITING,HFNS_STAGED);
    if (old == HFNS_STAGED) return cell;
    if (old == HFNS_WRITING || old == HFNS_DONE) InterlockedExchange(&cell->repeated,1);
    return NULL;
}

static uint8_t CsNsQuery(uintptr_t manager, uintptr_t output, const float* point, float radius,
    const uint64_t* mask, uint16_t* scratch)
{
    CsNsQueryCell* cell = CsNsWorkerCell(manager,output,mask);
    CsNsWorker worker = {.frame=&g_csNsBatch.snapshot,
        .query=cell ? &cell->receipt : NULL, .manager=manager};
    CsNsWorker* parent = g_csNsWorker;
    g_csNsWorker = cell ? &worker : NULL;
    const uint8_t result = g_csNsQueryNext(manager,output,point,radius,mask,scratch);
    g_csNsWorker = parent;
    if (cell) InterlockedExchange(&cell->state,HFNS_DONE);
    return result;
}

static int CsNsReadReceivers(uintptr_t* identity, HfnvReceivers* result)
{
    uintptr_t p, entries;
    HfnvReceivers r = {0};
    if (!EvpPtr(g_eventsGame + HFNS_RECEIVERS,&p) || !EvpPtr(p + 0x12e0,&r.records) ||
        SafeRead(p + 0x12b4,&r.count,sizeof r.count) || r.count > HFNS_QUEUE_CAP ||
        !EvpPtr(p + 0x12c0,&entries) || SafeRead(p + 0x12c8,&r.capacity,sizeof r.capacity) ||
        r.capacity < r.count || r.capacity > HFNS_MAP_CAP ||
        SafeRead(p + 0x12cc,&r.emptyKey,sizeof r.emptyKey) ||
        SafeRead(entries,g_csNsBatch.map,sizeof *g_csNsBatch.map * r.capacity)) return 0;
    r.map = g_csNsBatch.map;
    uint32_t* index = g_csNsBatch.receiverByIndex;
    memset(index,0,r.count * sizeof *index);
    for (uint32_t i = 0; i < r.capacity; ++i)
    {
        const HfnvReceiverEntry e = r.map[i];
        if (e.entity == r.emptyKey || e.index >= r.count) continue;
        index[e.index] = e.entity && e.entity != UINT32_MAX && !index[e.index] ? e.entity : UINT32_MAX;
    }
    r.byIndex = index;
    *identity = p;
    *result = r;
    return 1;
}

/* Require the whole native partition and its exact manager, not a guessed worker or its name. */
static int CsNsJobPartition(uint32_t** rows, uint32_t n, uintptr_t* manager, uint32_t* queries)
{
    if (!rows || n == 0 || n > 4 || !EvpPtr(g_eventsGame + HFNS_MANAGER,manager) ||
        SafeRead(*manager + HFNS_QUEUE_COUNT,queries,sizeof *queries) || !*queries ||
        *queries > HFNS_QUEUE_CAP) return 0;
    uint32_t end = 0;
    for (uint32_t i = 0; i < n; ++i)
    {
        uintptr_t site;
        CsNsJobRow row;
        if (SafeRead((uintptr_t)&rows[i],&site,sizeof site) ||
            site != *manager + HFNS_JOB_ROWS + i * sizeof row ||
            SafeRead(site,&row,sizeof row) || row.manager != *manager || row.done ||
            row.first != end || row.end <= end || row.end > *queries) return 0;
        end = row.end;
    }
    return end == *queries;
}

static int CsNsOpenReceiver(CsNsBatch* b, uint32_t i, const HfnvReceivers* receivers)
{
    uintptr_t output = 0;
    if (SafeRead(b->manager + HFNS_QUEUE + i * sizeof(CsNsQueueRow),&output,sizeof output)) return 0;
    CsNsQueryCell* cell = &b->queries[i];
    for (uint32_t j = 0; j < i; ++j)
        if (b->queries[j].receipt.output == output && b->queries[j].state != HFNS_EMPTY)
        {
            b->queries[j].state = cell->state = HFNS_DUPLICATE;
            cell->receipt.output = output;
            return 0;
        }
    const uint32_t entity = HfnvOutputEntity(receivers,output);
    HfsTarget target;
    if (!entity || !g_csNsTargetOf(b->snapshot.world,entity,&target) ||
        !HfnvOpen(&b->snapshot,&cell->receipt,output,receivers,target)) return 0;
    cell->state = HFNS_STAGED;
    return 1;
}

static void CsNsCloseBatch(CsNsBatch* b)
{
    CsNativeVolumeEnd(&g_csNsState,&b->snapshot);
    b->count = 0;
}

static int CsNsTrackedFields(void)
{
    for (unsigned i = 0; i < HFS_AREAS; ++i)
        if (g_csNsState.fields[i].key.incarnation) return 1;
    return 0;
}

static void CsNsOpenBatch(uint32_t** rows, uint32_t n)
{
    CsNsBatch* b = &g_csNsBatch;
    HfcTime now;
    HfnvReceivers receivers;
    if (!CsOnGameThread() || !CsLifecycleAllowed() || g_csNsState.liveFrame || !CsNsTrackedFields() ||
        CsNativeMissionTime(&now) != HFC_ACTIVE || !CsNsJobPartition(rows,n,&b->manager,&b->count) ||
        !CsNsReadReceivers(&b->receiverManager,&receivers) || !CsNativeVolumeFrame(&g_csNsState,now.world,&b->snapshot)) return;
    if (b->snapshot.count)
    {
        int any = 0;
        memset(b->queries,0,sizeof b->queries);
        for (uint32_t i = 0; i < b->count; ++i) any |= CsNsOpenReceiver(b,i,&receivers);
        if (any) { InterlockedExchange(&b->published,1); return; }
    }
    if (CsNativeVolumeJoin(&g_csNsState,&b->snapshot)) CsNsCloseBatch(b);
}

static uint32_t CsNsKick(void* fn, uint32_t** rows, const char* name, uint32_t flags,
    int32_t priority, uint32_t count, void* extra)
{
    if ((uintptr_t)fn == g_eventsGame + HFNS_WORKER && InterlockedCompareExchange(&g_csNsWorkerLive,0,0) == 1)
        CsNsOpenBatch(rows,count);
    return g_csNsKickNext(fn,rows,name,flags,priority,count,extra);
}

static void CsNsDrainQueries(CsNsBatch* b)
{
    uintptr_t receiverManager;
    HfnvReceivers current;
    if (!CsNsReadReceivers(&receiverManager,&current) || receiverManager != b->receiverManager) return;
    for (uint32_t i = 0; i < b->count; ++i)
    {
        CsNsQueryCell* cell = &b->queries[i];
        if (InterlockedCompareExchange(&cell->state,0,0) != HFNS_DONE ||
            InterlockedCompareExchange(&cell->repeated,0,0) || !cell->receipt.count) continue;
        HfnvQuery* q = &cell->receipt;
        HfsTarget live;
        if (g_csNsTargetOf(b->snapshot.world,HfnvOutputEntity(&current,q->output),&live))
            CsNativeVolumeDrain(&g_csNsState,&b->snapshot,q,q->output,&current,live,CsNsCurrentReceipt);
    }
}

static void CsNsDrainJoined(void)
{
    CsNsBatch* b = &g_csNsBatch;
    uintptr_t manager;
    uint32_t count;
    uint8_t scheduled;
    if (!CsOnGameThread() || InterlockedCompareExchange(&g_csNsWorkerLive,0,0) != 1 ||
        InterlockedCompareExchange(&b->published,0,0) != 1) return;
    if (!EvpPtr(g_eventsGame + HFNS_MANAGER,&manager) || manager != b->manager ||
        SafeRead(manager + HFNS_QUEUE_COUNT,&count,sizeof count) ||
        SafeRead(manager + 0x134d00,&scheduled,sizeof scheduled))
    {
        /* A join of another manager does not prove the original workers are done. Leave the
         * snapshot intact until process exit, and refuse new work through this provider. */
        InterlockedExchange(&g_csNsWorkerLive,-1);
        g_csNsCatalogueChanged = 1;
        Note("native status fields: disabled after unverified worker join");
        return;
    }
    if (count || scheduled || InterlockedExchange(&b->published,0) != 1) return;
    if (!CsNativeVolumeJoin(&g_csNsState,&b->snapshot))
    {
        g_csNsState.liveFrame = g_csNsState.joinedFrame = 0;
        b->count = 0;
        return;
    }
    CsNsDrainQueries(b);
    CsNsCloseBatch(b);
}

static void CsNsJoin(void* entities)
{
    g_csNsJoinNext(entities);
    CsNsDrainJoined();
}

static void CsNsStandaloneJoin(void)
{
    g_csNsStandaloneNext();
    CsNsDrainJoined();
}

/* Pin each call boundary and both paths that wait for this manager's four worker rows. */
static const struct { uint32_t rva; uint8_t size, bytes[40]; } kCsNsWorkerPins[] = {
    {0x006964d7u, 13u, {0x80,0xb8,0x08,0xc8,0x40,0x00,0x00,0x0f,0x84,0x9c,0x00,0x00,0x00}},
    {0x00696544u, 34u, {0x48,0x63,0x8f,0x9c,0x10,0x13,0x00,0x8d,0x41,0x01,0x89,0x87,0x9c,0x10,0x13,0x00,0x48,0x8d,0x81,0x04,0x7a,0x00,0x00,0x48,0x8d,0x0c,0x80,0x49,0x8d,0x87,0x30,0x0b,0x00,0x00}},
    {0x013ce856u, 32u, {0x66,0x0f,0xdb,0xc8,0xf3,0x0f,0x7f,0x4d,0x90,0x90,0x48,0x83,0x38,0x00,0x75,0x10,0xff,0xc1,0x48,0x83,0xc0,0x08,0x83,0xf9,0x02,0x72,0xef,0xe9,0x2a,0x0a,0x00,0x00}},
    {0x013ce94eu, 19u, {0x48,0x8b,0x84,0x1e,0x20,0xc0,0x00,0x00,0x41,0x0f,0x28,0xf3,0x48,0x89,0x87,0x48,0x02,0x00,0x00}},
    {0x013ce97au, 18u, {0x8b,0x8c,0x18,0x28,0xc0,0x00,0x00,0x89,0x8f,0x50,0x02,0x00,0x00,0xe9,0xef,0x07,0x00,0x00}},
    {0x013cf198u, 20u, {0x4d,0x03,0xc7,0x0f,0x1f,0x44,0x00,0x00,0x4d,0x63,0x08,0x45,0x85,0xc9,0x0f,0x84,0xe2,0x00,0x00,0x00}},
    {0x013ce680u, 27u, {0x48,0x8b,0xc4,0x55,0x53,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56,0x48,0x8d,0xa8,0x28,0xff,0xff,0xff,0x48,0x81,0xec,0xa0,0x01,0x00,0x00}},
    {0x013cf464u, 16u, {0x48,0x89,0x44,0x24,0x20,0xf2,0x0f,0x11,0x44,0x24,0x30,0xe8,0x0c,0xf2,0xff,0xff}},
    {0x00ab5a6cu, 25u, {0x48,0x8d,0x0d,0x6d,0x99,0x91,0x00,0x45,0x33,0xc9,0x44,0x89,0x6c,0x24,0x20,0x4c,0x8b,0x90,0x88,0x00,0x00,0x00,0x41,0xff,0xd2}},
    {0x013cf59eu, 21u, {0x48,0x8d,0x0d,0x3b,0xfe,0xff,0xff,0x45,0x33,0xc9,0xc7,0x44,0x24,0x20,0x01,0x00,0x00,0x00,0xff,0x90,0x88}},
    {0x013cf5e0u, 22u, {0x40,0x56,0x48,0x83,0xec,0x20,0x48,0x8b,0x35,0x33,0xd9,0x0a,0x02,0x80,0xbe,0x01,0x4d,0x13,0x00,0x00,0x74,0x5e}},
    {0x013cf633u, 39u, {0x48,0x83,0xc3,0x18,0x48,0x83,0xef,0x01,0x75,0xd3,0x48,0x8b,0x5c,0x24,0x30,0x89,0xbe,0x9c,0x10,0x13,0x00,0x40,0x88,0xbe,0x00,0x4d,0x13,0x00,0x48,0x8b,0x7c,0x24,0x38,0x48,0x83,0xc4,0x20,0x5e,0xc3}},
    {0x013cf47bu, 17u, {0x48,0x8d,0x4c,0x24,0x40,0xc7,0x43,0x10,0x01,0x00,0x00,0x00,0xe8,0x94,0xc7,0x36,0x00}},
};

static int CsNsWorkerPins(uintptr_t game, uintptr_t exe)
{
    for (size_t i = 0; i < sizeof kCsNsWorkerPins / sizeof *kCsNsWorkerPins; ++i)
        if (!PinMatches(game + kCsNsWorkerPins[i].rva,kCsNsWorkerPins[i].bytes,kCsNsWorkerPins[i].size)) return 0;
    for (size_t i = 0; i < AQ_GAME_PINS; ++i)
        if ((kAqGamePins[i].rva == AQ_JOIN || kAqGamePins[i].rva == 0xFDB330u) &&
            !PinMatches(game + kAqGamePins[i].rva,kAqGamePins[i].bytes,kAqGamePins[i].size)) return 0;
    return PinMatches(exe + AQ_RUN_JOB,kAqExePins[0].bytes,kAqExePins[0].size) &&
        PinMatches(game + HFNS_SHAPE_BRANCH + 7 - sizeof kCsNsShapeWitness,kCsNsShapeWitness,sizeof kCsNsShapeWitness);
}

typedef struct CsNsSite
{
    uintptr_t at;
    const uint8_t* original;
    size_t length;
    uint8_t jump[7];
} CsNsSite;

static int CsNsPrepareSites(uint8_t* page, uintptr_t game, CsNsSite* sites, size_t count)
{
    for (size_t i = 0; i < count; ++i)
    {
        CsNsSite* s = &sites[i];
        int32_t rel;
        if (!CsBlastStatusRel(s->at + 5,(uintptr_t)(page + 512*i),&rel)) return 0;
        memcpy(s->jump + 1,&rel,sizeof rel);
    }
    CsNsStubCode(page,(uintptr_t)CsNsStockShapePassed,sites[0].at + sites[0].length);
    for (size_t i = 1; i <= 2; ++i)
    {
        const uintptr_t next = sites[i].at + sites[i].length;
        CsNsChoiceStubCode(page + 512*i,(uintptr_t)CsNsSkipZeroMetadata,next,next,sites[i].original,sites[i].length);
    }
    CsNsChoiceStubCode(page + 1536,(uintptr_t)CsNsAllowZeroMaskCandidate,
        game + HFNS_SHAPE_ENTRY,game + HFNS_SHAPE_SKIP,NULL,0);
    return 1;
}

static int CsNsInstallSites(uintptr_t game)
{
    uint8_t* page = AllocateNearGame(game,0x1000);
    if (!page) return 0;
    /* The gate goes last. Earlier sites only observe or replay stock until a gate arrives. */
    CsNsSite sites[] = {
        {game + HFNS_SHAPE_BRANCH,kCsNsShapeOriginal,sizeof kCsNsShapeOriginal,{0xe9,0,0,0,0,0x90,0x90}},
        {game + HFNS_META_A,kCsNsMetaAOriginal,sizeof kCsNsMetaAOriginal,{0xe9,0,0,0,0,0x90,0x90}},
        {game + HFNS_META_B,kCsNsMetaBOriginal,sizeof kCsNsMetaBOriginal,{0xe9,0,0,0,0,0x90}},
        {game + HFNS_ZERO_BRANCH,kCsNsZeroOriginal,sizeof kCsNsZeroOriginal,{0xe9,0,0,0,0}}
    };
    const size_t count = sizeof sites / sizeof *sites;
    DWORD protect;
    if (!CsNsPrepareSites(page,game,sites,count) || !VirtualProtect(page,0x1000,PAGE_EXECUTE_READ,&protect))
    { VirtualFree(page,0,MEM_RELEASE); return 0; }
    FlushInstructionCache(GetCurrentProcess(),page,0x1000);
    size_t i = 0;
    while (i < count && CsStatusPatchSite(sites[i].at,sites[i].original,sites[i].jump,sites[i].length)) ++i;
    if (i == count) return 1;
    if (i == 0) VirtualFree(page,0,MEM_RELEASE);
    /* A worker may already be inside a published stub, even after the site is restored. */
    while (i > 0)
    {
        const CsNsSite* s = &sites[--i];
        CsStatusPatchSite(s->at,s->jump,s->original,s->length);
    }
    return 0;
}

static int CsNsInstallWorkers(uintptr_t game, uintptr_t exe, CsNsTargetFn identify)
{
    if (!identify || !exe || !CsNsWorkerPins(game,exe)) return 0;
    const struct { uintptr_t at; void *detour, **next; } hooks[] = {
        {game + HFNS_QUERY,(void*)CsNsQuery,(void**)&g_csNsQueryNext},
        {game + AQ_JOIN,(void*)CsNsJoin,(void**)&g_csNsJoinNext},
        {game + HFNS_STANDALONE_JOIN,(void*)CsNsStandaloneJoin,(void**)&g_csNsStandaloneNext},
        {exe + AQ_RUN_JOB,(void*)CsNsKick,(void**)&g_csNsKickNext}
    };
    size_t i = 0;
    const size_t total = sizeof hooks / sizeof *hooks;
    while (i < total && !LoaderHook("native status field worker",hooks[i].at,hooks[i].detour,hooks[i].next)) ++i;
    if (i == total && CsNsInstallSites(game))
    {
        g_csNsTargetOf = identify;
        InterlockedExchange(&g_csNsWorkerLive,1);
        return 1;
    }
    while (i > 0) { --i; HookRemove(NULL,hooks[i].at,hooks[i].detour); }
    return 0;
}
