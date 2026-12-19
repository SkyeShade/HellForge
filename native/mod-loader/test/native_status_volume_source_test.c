// SPDX-License-Identifier: GPL-3.0-or-later
#undef NDEBUG
#define main VolumeRegistryFixture
#include "custom_status_loader_fixture.c"
#undef main
#include "../native_explosion_request.h"

#define EXP_VANILLA 423u
#define EXP_MAX_NEW 10u
#define COVER_EXPLOSIONS 0x1110u
static uintptr_t g_eventsGame = 0x1000u;
static unsigned char queueMem[0x28u + 0x98u], arena[0x120040u], moved[0x120040u], row[128], spec[40], replacement[40];
static uintptr_t templateTable[30];
static uintptr_t manager, rowPtr;
static uint64_t world = 91;
static HfMod mod = {"test.native.volume",0,0,0};
static float point[3] = {2,3,4};
static unsigned calls;
static uint32_t returnSerial;
static void W32(void* p,uint32_t n) { memcpy(p,&n,sizeof n); }
static int SafeRead(uintptr_t p,void* dest,size_t n)
{
    const uintptr_t table=g_eventsGame+0x37c5e90u;
    if (p>=table && p-table<sizeof templateTable) { memcpy(dest,(const char*)templateTable+(p-table),n);return 0; }
    memcpy(dest,(const void*)p,n);return 0;
}
static int CsManagedAreaRead(void* user,uintptr_t p,void* dest,size_t n)
{ (void)user;return !SafeRead(p,dest,n); }
static int EvpPtr(uintptr_t address,uintptr_t* out)
{ *out = address==g_eventsGame+COVER_EXPLOSIONS ? (uintptr_t)queueMem : manager;return *out!=0; }
static HfcState CsNativeMissionTime(HfcTime* t) { *t=(HfcTime){world,100};return world?HFC_ACTIVE:HFC_INACTIVE; }
static uintptr_t CsInstalledExplosionRow(uintptr_t game,uint32_t type,const HfMod** owner)
{ assert(game==g_eventsGame);*owner=&mod;return type==424 && !ModGone(&mod)?rowPtr:0; }
#include "../native_status_recipe.h"
#define EXP_NATIVE_FIELD_AT 0x64u
static HfnrTemplate authored;
static const HfnrTemplate* CsNsAuthoredTemplate(uint32_t source,const HfMod* owner)
{
    return source == 424 && owner == &mod && authored.radius > 0 ? &authored : NULL;
}
#include "../native_status_volume_source.c"

typedef struct Explosion { HfnrTemplate nativeField; } Explosion;
static Explosion g_explosions[EXP_MAX_NEW];
typedef struct ActHealth { int unused; } ActHealth;
static unsigned localAuthority = 1;
static uint32_t localAvatar = 101;
static int localDowned;
static uint64_t expectedAuthoredCredit = 9;
static uint32_t expectedAuthoredSource = 101;

static const char* g_build = "25480438";
static uint32_t ActLocalAvatar(uintptr_t g,int dummy,ActHealth* h,const char** r)
{ (void)g; (void)h; (void)r; return localDowned && !dummy ? 0 : localAvatar; }
static uint64_t ActLocalPeer(uintptr_t g) { (void)g; return 9; }
static int ActMission(uintptr_t g,int* host,void* state)
{ (void)g; (void)state; *host = localAuthority; return 1; }
static int RefStatusKnown(uint32_t id) { return id == 12; }
static uint32_t ApiAddExplosion(HfMod* owner,const HfExplosion* def)
{ assert(owner == &mod && def); return 424; }
static int g_csProjectileFieldWanted;
static void InterlockedExchange(int* p,int n) { *p=n; }
#include "../native_status_authoring.c"
#include "../native_status_projectile_queue.h"

static uint32_t CreateAuthored(uintptr_t a,const void* v,const float* pos,float x,float y,float z,
    uint32_t r,uint32_t s,uint64_t credit,uint32_t source)
{
    assert(!a && v != &authored.spec && !memcmp(v,&authored.spec,sizeof authored.spec));
    assert(pos[0]==1 && pos[1]==2 && pos[2]==3 && x==40 && y==40 && z==11.5f);
    assert(!r && !s && credit==expectedAuthoredCredit && source==expectedAuthoredSource);
    ++calls;
    W32(arena+HFNS_COUNT,1); W32(arena+HFNS_FIELDS+0x18,45);
    return 45;
}


static uint32_t Create(uintptr_t a,const void* v,const float* pos,float x,float y,float z,
    uint32_t r,uint32_t s,uint64_t credit,uint32_t source)
{
    assert(a==16 && !memcmp(v,spec,sizeof spec) && pos==point && x==4.5f && y==-5.25f && z==.75f &&
        r==0xfa000007u && s==0x80000019u && credit==UINT64_C(0x100000009) && source==101u);
    ++calls;return returnSerial;
}
static uint32_t Forward(uintptr_t caller)
{
    HfnrSpec callerCopy;
    memcpy(&callerCopy,spec,sizeof callerCopy);
    const CsNsArgs args={16,&callerCopy,point,4.5f,-5.25f,.75f,0xfa000007u,0x80000019u,UINT64_C(0x100000009),101u};
    return CsNsForwardCreate(caller,&args);
}
static void CoOpProjectile(int host,uint32_t owner,uint32_t source,uint64_t credit,int observed)
{
    const HfmadExplosion requestData={{1,2,3},424,source,owner,credit};
    memcpy(queueMem+HFMAD_REQUEST_BASE,&requestData,sizeof requestData);
    W32(arena+HFNS_COUNT,0);
    CsNsOrigin origin={0};
    const uintptr_t request=(uintptr_t)(queueMem+HFMAD_REQUEST_BASE);
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&origin));

    HfnqState proof={0};
    HfnqSync(&proof,world,(uintptr_t)queueMem,0);
    HfnqAppend(&proof,0,1,observed ? &requestData : NULL,&requestData,NULL);
    assert(HfnqOpen(&proof,1));
    origin.projectile=HfnqTake(&proof,0,&origin.request,NULL);
    assert(origin.projectile==observed);
    const unsigned before=calls;
    localAuthority=host;
    expectedAuthoredCredit=credit;
    expectedAuthoredSource=source;
    const unsigned creates=observed;
    CsNsSpawnAuthored(&origin);
    assert(calls==before+creates);
    CsNsSpawnAuthored(&origin);
    assert(calls==before+creates);
    if (creates)
    {
        assert(g_cs.areaCount==1 && g_csNsReceipts[0].request.creditor==credit);
        mod.removing=1;CsNsRetireVanished();assert(!g_cs.areaCount);mod.removing=0;
    }
}

/* Same admitted queue bytes, then the direct owner link is revoked during
 * ordinary processing. A named-only field does not need a pulse to exist. */
static int IndirectAuthoredField(void)
{
    const HfmadExplosion data={{1,2,3},424,203,202,12};
    const HfnqIndirect captured={.sourceBirth=51,.ownerBirth=52,.avatarBirth=53,.handle=7,.avatar=101,.player=11};
    HfnqIndirect accepted={0},changed=captured;
    ++changed.handle;
    memcpy(queueMem+HFMAD_REQUEST_BASE,&data,sizeof data);
    W32(arena+HFNS_COUNT,0);
    CsNsOrigin origin={0};
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,(uintptr_t)(queueMem+HFMAD_REQUEST_BASE),&origin));
    HfnqState proof={0};
    HfnqSync(&proof,world,(uintptr_t)queueMem,0);
    HfnqAppend(&proof,0,1,&data,&data,&captured);
    assert(HfnqOpen(&proof,1) && HfnqTake(&proof,0,&origin.request,&accepted));
    assert(HfnqSameIndirect(&accepted,&captured));
    const int before=HfnqAdmit(1,&accepted,&captured);
    assert(before);
    HfnqClose(&proof,0);
    const unsigned beforeCreates=calls;
    localAuthority=0;
    expectedAuthoredCredit=data.creditor;
    expectedAuthoredSource=data.source;
    origin.projectile=HfnqAdmit(before,&accepted,&changed);
    CsNsSpawnRecordedAuthored(&origin,accepted.player!=0);
    if (calls!=beforeCreates || g_cs.areaCount || origin.attempted)
    {
        fputs("RED: revoked indirect projectile witness made an authored field\n",stderr);
        return 0;
    }
    assert(!HfnqAdmit(before,&accepted,NULL) && !HfnqAdmit(0,&accepted,&captured));
    /* Losing the proven actor link must not fall through even if the reused
     * numeric raw actor now looks like the local avatar. */
    localAuthority=1;
    localAvatar=data.owner;
    CsNsSpawnRecordedAuthored(&origin,accepted.player!=0);
    assert(calls==beforeCreates && !g_cs.areaCount && !origin.attempted);
    localAvatar=101;
    localAuthority=0;
    origin.projectile=HfnqAdmit(before,&accepted,&captured);
    CsNsSpawnRecordedAuthored(&origin,accepted.player!=0);
    assert(calls==beforeCreates+1 && g_cs.areaCount==1);
    mod.removing=1;CsNsRetireVanished();assert(!g_cs.areaCount);mod.removing=0;
    return 1;
}

static int KnownFieldStatus(uint32_t id) { return id==12 || id==14 || id==25; }

static uint64_t FixtureFieldGeneration(const HfMod* editor,HfsKey key)
{
    return key.kind==HF_STATUS_BIND_NATIVE_AREA && key.source==424 ? CsNsPublishedGeneration(424,editor) : 0;
}

static const void* observedTemplate;
static HfnrSpec observedField;
static uint32_t CreateMixed(uintptr_t a,const void* v,const float* pos,float x,float y,float z,
    uint32_t r,uint32_t s,uint64_t credit,uint32_t source)
{
    (void)a; (void)pos; (void)x; (void)y; (void)z; (void)r; (void)s;
    assert(credit==9 && source==101);
    observedTemplate=v;
    memcpy(&observedField,v,sizeof observedField);
    memset(arena+HFNS_FIELDS,0,80);
    W32(arena+HFNS_COUNT,1);
    W32(arena+HFNS_FIELDS+0x18,77);
    memcpy(arena+HFNS_FIELDS+0x24,v,sizeof observedField);
    uint64_t mask=0;
    for (unsigned i=0;i<4 && observedField.slots[i].id;++i) mask|=UINT64_C(1)<<observedField.slots[i].id;
    memcpy(arena+HFNS_FIELDS+8,&mask,sizeof mask);
    return 77;
}

static void TypedFieldChoice(HfMod* editor,unsigned i,uint32_t kind,uint32_t stock,float strength,uint64_t generation)
{
    const HfStatusBindingTarget target={.size=sizeof target,.kind=HF_STATUS_BIND_NATIVE_AREA,.slot=i,.source=424};
    const HfStatusSlotChoice choice={.size=sizeof choice,.kind=kind,.stock_id=stock,.strength=strength};
    const uint64_t token=ApiPrepareStatusSlot(editor,&target,&choice,generation,0,0);
    assert(token && ApiFinishStatusBinding(editor,token,1)==HF_STATUS_SAVE_COMMITTED);
}

static int FieldClock(uint64_t* observed,double* now) { *observed=world; *now=2; return 1; }
static int FieldRecipient(uint64_t w,HfsTarget t) { return w==world && t.entity==11 && t.incarnation==100; }

static void StockFieldContact(uint32_t named)
{
    HfnvFrame frame={0};
    HfnvQuery query={0};
    const HfnvReceiverEntry map[]={{11,0}};
    const HfnvReceivers receivers={0x10000,1,UINT32_MAX,map,1,NULL};
    const uintptr_t output=0x10000+0xb30;
    const HfsTarget target={11,100};
    g_csWorldClock=FieldClock;
    g_csNativeAreaRecipientValid=FieldRecipient;
    assert(CsNativeVolumeFrame(&g_csNsState,world,&frame) && HfnvOpen(&frame,&query,output,&receivers,target));
    HfnvAccepted(&frame,&query,output,77,.5f,0);
    assert(CsNativeVolumeJoin(&g_csNsState,&frame));
    assert(CsNativeVolumeDrain(&g_csNsState,&frame,&query,output,&receivers,target,CsNsCurrentReceipt)==1);
    assert(lastContact.kind==HF_STATUS_BIND_NATIVE_AREA && lastContact.source==424 && lastContact.slot==1 &&
        lastContact.strength==1.f && HfsActive(&g_cs,target,named,2));
    assert(!CsNativeVolumeDrain(&g_csNsState,&frame,&query,output,&receivers,target,CsNsCurrentReceipt));
    CsNativeVolumeEnd(&g_csNsState,&frame);
}

static void MixedFieldFixture(uint32_t named)
{
    HfMod editor={"fixture.editor",1,0,0};
    g_csReadyGeneration=FixtureFieldGeneration;
    g_csStockIdOk=KnownFieldStatus;
    g_csExclusiveMask |= 1u<<HF_STATUS_BIND_NATIVE_AREA;
#ifdef HFNS_MIXED_FIELD
    g_csNativeStockChoice=CsNsNativeStockChoice;
#endif
    authored.radius=0;
    manager=(uintptr_t)arena;
    rowPtr=(uintptr_t)row;
    W32(row+EXP_NATIVE_FIELD_AT,9);
    templateTable[9]=(uintptr_t)spec;
    const HfnrSpec baseline={.type=9,.slots={{12,42},{14,63},{25,80}},.reserved=0x45bc2307u};
    memcpy(spec,&baseline,sizeof baseline);
    const HfsKey namedSlot={HF_STATUS_BIND_NATIVE_AREA,424,1};
    assert(HfsUnbind(&g_cs,namedSlot,&mod,0));
    const uint64_t generation=CsNsRefreshSource(424);
    const HfStatusBindingTarget stockTarget={.size=sizeof stockTarget,.kind=HF_STATUS_BIND_NATIVE_AREA,.source=424,.slot=0};
    HfStatusSlotValue value={.size=sizeof value};
    assert(ApiGetStatusSlot(&editor,&stockTarget,&value) && value.current.kind==HF_STATUS_SLOT_STOCK &&
        value.current.stock_id==12 && value.current.strength==42 && value.base.strength==42);

    const HfmadExplosion requestData={{1,2,3},424,101,101,9};
    memcpy(queueMem+HFMAD_REQUEST_BASE,&requestData,sizeof requestData);
    CsNsOrigin origin={0};
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,(uintptr_t)(queueMem+HFMAD_REQUEST_BASE),&origin));
    g_csNsOrigin=&origin;
    g_csNsCreateOriginal=CreateMixed;
    HfnrSpec callerCopy=baseline; /* The stock caller passes its own exact forty-byte stack copy. */
    const CsNsArgs args={16,&callerCopy,point,4.5f,-5.25f,.75f,0,0,9,101};
    assert(CsNsForwardCreate(HFNS_CREATE_RETURN,&args)==77 && observedTemplate==&callerCopy &&
        !memcmp(&observedField,&baseline,sizeof baseline) && !g_cs.areaCount);

    /* All edits are typed transactions; the Custom slot uses the author default. */
    assert(HfsBind(&g_cs,namedSlot,&mod,named,2,0));
    TypedFieldChoice(&editor,0,HF_STATUS_SLOT_STOCK,12,17,generation);
    TypedFieldChoice(&editor,2,HF_STATUS_SLOT_EMPTY,0,0,generation);
    origin.creditedPlayer=551; /* Synthetic native roster attestation before constructor. */
    assert(CsNsForwardCreate(HFNS_CREATE_RETURN-1,&args)==77 && observedTemplate==&callerCopy && !g_cs.areaCount);
    callerCopy.reserved^=1u;
    assert(CsNsForwardCreate(HFNS_CREATE_RETURN,&args)==77 && observedTemplate==&callerCopy && !g_cs.areaCount);
    assert(observedField.reserved==callerCopy.reserved);
    callerCopy=baseline;
    assert(CsNsForwardCreate(HFNS_CREATE_RETURN,&args)==77 && observedTemplate!=&callerCopy);
    assert(!memcmp(&callerCopy,&baseline,sizeof baseline) && observedField.reserved==baseline.reserved);
    assert(observedField.slots[0].id==12 && observedField.slots[0].strength==17 &&
        !observedField.slots[1].id && !observedField.slots[2].id && !memcmp(spec,&baseline,sizeof baseline));
    const HfsFieldKey key=g_csNsState.fields[0].key;
    const HfsArea* field=HfsAreaOf(&g_cs,key);
    assert(field && field->slots[1].id==named && field->slots[1].strength==2 && !field->slots[0].id);
    CsNsPublishStockProjectile(&origin);
    assert(!g_csNsReceipts[0].projectile); /* A manual request with the same peer alone is not enough. */
    const CsNsOrigin beforePublish=origin;
    HfnqState accepted={0};
    HfnqSync(&accepted,world,(uintptr_t)queueMem,0);
    HfnqAppend(&accepted,0,1,&requestData,&requestData,NULL);
    assert(HfnqOpen(&accepted,1) && HfnqTake(&accepted,0,&origin.request,NULL));
    origin.projectile=1;
    CsNsPublishStockProjectile(&origin);
    assert(g_csNsReceipts[0].projectile && g_csNsReceipts[0].request.creditor==9);
    StockFieldContact(named);
    TypedFieldChoice(&editor,1,HF_STATUS_SLOT_STOCK,25,22,generation);
    assert(field->slots[1].id==named); /* A live field retains both choices from the same birth. */
    CsNativeVolumeRetire(&g_csNsState,key);
    assert(CsNsForwardCreate(HFNS_CREATE_RETURN,&args)==77 && !g_cs.areaCount &&
        observedField.slots[0].id==12 && observedField.slots[1].id==25 && observedField.slots[1].strength==22);
    origin=beforePublish;
    TypedFieldChoice(&editor,0,HF_STATUS_SLOT_EMPTY,0,0,generation);
    assert(CsNsForwardCreate(HFNS_CREATE_RETURN,&args)==77 && observedField.slots[0].id==25 &&
        observedField.slots[0].strength==22 && !observedField.slots[1].id);
    for (unsigned i=0;i<4;++i) TypedFieldChoice(&editor,i,HF_STATUS_SLOT_INHERIT,0,0,generation);
    assert(HfsUnbind(&g_cs,namedSlot,&mod,0));
    for (unsigned i=0;i<4;++i)
    {
        const HfsKey selected={HF_STATUS_BIND_NATIVE_AREA,424,i};
        assert(HfsBind(&g_cs,selected,&mod,named,2,0));
        assert(CsNsForwardCreate(HFNS_CREATE_RETURN,&args)==77);
        const HfsFieldKey birth=g_csNsState.fields[0].key;
        const HfsArea* picked=HfsAreaOf(&g_cs,birth);
        assert(picked && picked->slots[i].id==named);
        for (unsigned j=0;j<4;++j) assert(j==i || !picked->slots[j].id);
        CsNativeVolumeRetire(&g_csNsState,birth);
        assert(HfsUnbind(&g_cs,selected,&mod,0));
    }
    const HfnrSpec nativeHole={.type=9,.slots={{12,42},{0,0},{25,80}}};
    memcpy(spec,&nativeHole,sizeof nativeHole);
    callerCopy=nativeHole;
    HfStatusBindingTarget pastEnd=stockTarget;
    pastEnd.slot=2;
    assert(ApiGetStatusSlot(&editor,&pastEnd,&value) && value.current.kind==HF_STATUS_SLOT_EMPTY);
    TypedFieldChoice(&editor,0,HF_STATUS_SLOT_STOCK,12,17,generation);
    assert(CsNsForwardCreate(HFNS_CREATE_RETURN,&args)==77 && observedField.slots[0].strength==17 &&
        !observedField.slots[1].id && !memcmp(spec,&nativeHole,sizeof nativeHole));
    g_csNsOrigin=NULL;
}

#ifndef HF_NATIVE_FIELD_SOURCE_TEST_ENTRY
#define HF_NATIVE_FIELD_SOURCE_TEST_ENTRY main
#endif
int HF_NATIVE_FIELD_SOURCE_TEST_ENTRY(void)
{
    const HfsKey k={HF_STATUS_BIND_NATIVE_AREA,424,1};
    HfStatusDef d={.size=sizeof d,.name="marker",.duration=3,.eligible=EnemiesOnly,.user=&mod};
    g_callingMod=&mod;g_modsSettingUp=1;uint32_t id=ApiRegisterStatus(&mod,&d);g_modsSettingUp=0;
    const HfMod* owners[]={&mod};assert(id && CsCommitOwners(NULL,0,owners,1) && HfsBind(&g_cs,k,&mod,id,1,0));
    HfmadExplosion req={.centre={1,2,3},.type=424,.source=101,.creditor=UINT64_C(0x100000009)};W32(queueMem+HFMAD_KICKED_COUNT,1);
    memcpy(queueMem+HFMAD_REQUEST_BASE,&req,sizeof req);manager=(uintptr_t)arena;rowPtr=(uintptr_t)row;
    W32(row+0x64,9);W32(spec,9);W32(replacement,9);templateTable[9]=(uintptr_t)spec;
    W32(arena+HFNS_COUNT,1);W32(arena+HFNS_FIELDS+0x18,0);
    const uintptr_t request=(uintptr_t)(queueMem+HFMAD_REQUEST_BASE);
    g_csNsCreateInstalled=g_csNsProcessInstalled=1;g_csNsCreateOriginal=Create;
    g_csExclusiveMask=1u<<HF_STATUS_BIND_NATIVE_AREA;
    assert(CsNsSourceBound(424));
    assert(!CsNsPublishedGeneration(424,&mod));
    const uint64_t first=CsNsRefreshSource(424);
    assert(first && CsNsPublishedGeneration(424,&mod)==first && !g_cs.areaCount);
    templateTable[9]=(uintptr_t)replacement;
    assert(!CsNsPublishedGeneration(424,&mod));
    const uint64_t next=CsNsRefreshSource(424);
    assert(next && next!=first && CsNsPublishedGeneration(424,&mod)==next && !g_cs.areaCount);
    W32(replacement,8);
    assert(!CsNsPublishedGeneration(424,&mod) && !CsNsRefreshSource(424));
    W32(row+0x64,30);
    assert(!CsNsPublishedGeneration(424,&mod) && !CsNsRefreshSource(424));
    W32(row+0x64,9);templateTable[9]=(uintptr_t)spec;
    assert(CsNsRefreshSource(424) && CsNsPublishedGeneration(424,&mod));
    CsNsOrigin o={0}; assert(!CsNsBegin(0,queueMem,request,&o) && !CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request+1,&o));
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&o) && o.source==424 && o.templateId==9);
    assert(Forward(HFNS_CREATE_RETURN)==0 && !g_cs.areaCount);
    g_csNsOrigin=&o;assert(Forward(0)==0 && !g_cs.areaCount);
    assert(Forward(HFNS_CREATE_RETURN)==0 && g_cs.areaCount==1 && CsNsCurrentReceipt(&g_csNsState.fields[0]));
    assert(g_csNsCatalogueChanged && g_csNsState.fields[0].zeroOnly);
    const uint32_t zeroBefore = 0;
    assert(!memcmp(arena+HFNS_FIELDS+8,&zeroBefore,sizeof zeroBefore));
    W32(arena+HFNS_FIELDS+8,4);
    assert(Forward(HFNS_CREATE_RETURN)==0 && g_cs.areaCount==1 && CsNsCurrentReceipt(&g_csNsState.fields[0]));
    assert(CsNsPublishedGeneration(424,&mod) && g_csNsCatalogueChanged);
    assert(Forward(HFNS_CREATE_RETURN)==0 && g_cs.areaCount==1);
    W32(arena+HFNS_COUNT,2);assert(!CsNsField(manager,0,NULL));W32(arena+HFNS_FIELDS+0x18,22);
    assert(CsNsCurrentReceipt(&g_csNsState.fields[0])); /* native compaction: same serial in the second slot */
    assert(HfsUnbind(&g_cs,k,&mod,0));CsNsRetireVanished();assert(g_cs.areaCount==1);
    manager=(uintptr_t)moved;W32(moved+HFNS_COUNT,1);
    assert(!CsNsCurrentReceipt(&g_csNsState.fields[0]));CsNsRetireVanished();assert(!g_cs.areaCount);
    assert(HfsBind(&g_cs,k,&mod,id,1,0));
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&o));returnSerial=33;
    W32(moved+HFNS_FIELDS+0x18,33);W32(moved+HFNS_FIELDS+8,4);assert(Forward(HFNS_CREATE_RETURN)==33 && g_cs.areaCount==1);
    assert(!g_csNsState.fields[0].zeroOnly);
    mod.removing=1;CsNsRetireVanished();assert(!g_cs.areaCount);mod.removing=0;
    W32(row+0x64,0);assert(!CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&o));W32(row+0x64,9);
    assert(CsNsSourceBound(424) && CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&o));
    assert(calls==6 && g_csNsProcessInstalled && kCsNsCreate[0] && kCsNsCreateCall[0] && kCsNsSerial[0] && kCsNsReturn[0]);
    g_csNsOrigin=NULL;g_csNsCreateOriginal=Create;
    assert(CsNsCreate(16,spec,point,4.5f,-5.25f,.75f,0xfa000007u,0x80000019u,UINT64_C(0x100000009),101u)==33);
    const HfExplosion explosion = {.size=sizeof explosion,.base=28};
    const HfNativeStatusField field = {.size=sizeof field,.radius=40,.seconds=11.5f};
    assert(!ApiAddNativeFieldExplosion(&mod,&explosion,&field));
    g_modsSettingUp=1;
    g_build="unknown"; assert(!ApiAddNativeFieldExplosion(&mod,&explosion,&field));
    g_build="25480438"; assert(ApiAddNativeFieldExplosion(&mod,&explosion,&field)==424);
    g_modsSettingUp=0; authored=g_explosions[1].nativeField;
    assert(authored.radius == 40 && authored.seconds == 11.5f);
    assert(!CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&o)); /* No inherited field may be present. */
    W32(row+EXP_NATIVE_FIELD_AT,0);
    manager=(uintptr_t)arena; memset(arena+HFNS_FIELDS,0,80); W32(arena+HFNS_COUNT,0);
    req.source=101;req.owner=101;req.creditor=9;
    memcpy(queueMem+HFMAD_REQUEST_BASE,&req,sizeof req);
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&o) && !o.templateId && o.fieldTemplate==(uintptr_t)&authored);
    g_csNsCreateOriginal=CreateAuthored;
    const unsigned beforeAuthored=calls;
    CsNsSpawnAuthored(&o); assert(calls==beforeAuthored); /* Missing native allocator state. */
    W32(arena+0x48008,4096);W32(arena+0x12003c,45);
    CsNsSpawnAuthored(&o); assert(calls==beforeAuthored);
    W32(arena+0x48008,1);
    localAuthority=0;CsNsSpawnAuthored(&o);assert(calls==beforeAuthored);
    localAuthority=1;
    o.request.owner=0;CsNsSpawnAuthored(&o);assert(calls==beforeAuthored);
    o.request.owner=99;CsNsSpawnAuthored(&o);assert(calls==beforeAuthored);
    o.request.owner=101;
    localDowned=1;
    CsNsSpawnAuthored(&o);
    localDowned=0;
    assert(calls==beforeAuthored+1 && g_cs.areaCount==1 && g_csNsState.fields[0].serial==45);
    assert(g_csNsState.fields[0].zeroOnly && CsNsCurrentReceipt(&g_csNsState.fields[0]));
    CsNsSpawnAuthored(&o);assert(calls==beforeAuthored+1);
    assert(templateTable[9]==(uintptr_t)spec && CsNsSourceBound(424));
    mod.removing=1;CsNsRetireVanished();assert(!g_cs.areaCount);mod.removing=0;
    expectedAuthoredCredit=req.creditor=0;
    memcpy(queueMem+HFMAD_REQUEST_BASE,&req,sizeof req);
    W32(arena+HFNS_COUNT,0);
    assert(CsNsBegin(HFMAD_GATHER_RETURN,queueMem,request,&o));
    CsNsSpawnAuthored(&o);
    assert(g_cs.areaCount==1 && g_csNsReceipts[0].request.creditor==0);
    mod.removing=1;CsNsRetireVanished();assert(!g_cs.areaCount);mod.removing=0;
    assert(g_csProjectileFieldWanted);
    CoOpProjectile(0,101,101,9,1); /* Local joiner. */
    CoOpProjectile(1,202,203,12,1); /* Host replaying the remote projectile. */
    CoOpProjectile(0,202,203,12,1); /* Joiner replaying another participant. */
    CoOpProjectile(1,202,203,12,0); /* Same source and credit, but no native projectile witness. */
    if (!IndirectAuthoredField()) return 1;
    MixedFieldFixture(id);
    puts("native source: stock and authored field IDs, authorization, allocation, dedupe, retirement and native request credit passed");
    return 0;
}
