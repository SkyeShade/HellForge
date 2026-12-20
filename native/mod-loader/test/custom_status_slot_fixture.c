#define main prior_loader_fixture
#include "custom_status_loader_fixture.c"
#undef main

static int FixtureStock(uint32_t id) { return id == 7; }

static int FixtureCanDefine(const HfMod* mod, uint32_t source) { return mod && source == 10; }

static int CheckInitDefault(void)
{
    HfMod author = {"test.author", 0, 0, 0}, staged = {"test.author", 0, 0, 1};
    HfMod editor = {"editor", 1, 0, 0}, other = {"other", 0, 0, 1};
    const HfStatusBindingTarget target = {sizeof target, HF_STATUS_BIND_HIT, 10, 0, 0};
    const HfsKey key = {HF_STATUS_BIND_HIT,10,0};
    HfStatusDef def = {.size=sizeof def,.name="mark",.duration=2,.eligible=FixtureNeverApply};
    HfStatusBindingValue out = {.size=sizeof out};
    const HfMod* boot[] = {&author}, *next[] = {&staged};
    g_csCanBindHit = FixtureCanDefine;
    g_csReady = FixtureReady;
    g_csReadyGeneration = FixtureSourceGeneration;
    g_csExclusiveMask = 1u << HF_STATUS_BIND_HIT;
    acceptSource = 1;
    g_callingMod = &author;
    g_modsSettingUp = 1;
    const uint32_t old = ApiRegisterStatus(&author,&def);
    assert(old && ApiSetStatusBinding(&author,&target,"test.author:mark",21,0));
    assert(!HfsId(&g_cs,old) && !HfsRead(&g_cs,key,1));
    assert(ApiGetStatusBinding(&editor,&target,&out) && !out.base[0]);
    g_modsSettingUp = 0;
    assert(CsCommitOwners(NULL,0,boot,1));
    assert(CsSnapshot(key.kind,key.source,fixtureSourceGeneration).named[0].id == old);
    assert(ApiGetStatusBinding(&editor,&target,&out) && out.base_strength == 21);

    g_liveSetup = g_callingMod = &other;
    assert(ApiRegisterStatus(&other,&def));
    assert(!ApiSetStatusBinding(&other,&target,"other:mark",99,0));
    assert(CsForget(&other));

    g_liveSetup = g_callingMod = &staged;
    const uint32_t refused = ApiRegisterStatus(&staged,&def);
    assert(refused && ApiSetStatusBinding(&staged,&target,"test.author:mark",62,0));
    assert(!HfsId(&g_cs,refused) && HfsRead(&g_cs,key,1)->id == old);
    assert(CsForget(&staged));
    assert(HfsRead(&g_cs,key,1)->id == old);
    const uint32_t new = ApiRegisterStatus(&staged,&def);
    assert(new && ApiSetStatusBinding(&staged,&target,"test.author:mark",63,0));
    assert(ApiSetStatusBinding(&editor,&target,"test.author:mark",80,0));
    assert(CsCommitOwners(boot,1,next,1));
    staged.staging = 0;
    assert(ApiGetStatusBinding(&editor,&target,&out) && (out.flags & HF_STATUS_BIND_OVERRIDDEN) &&
        (out.flags & HF_STATUS_BIND_UNAVAILABLE) && out.base_strength == 63);
    assert(ApiSetStatusBinding(&editor,&target,NULL,0,0));
    const CsSlotSnapshot snapshot = CsSnapshot(key.kind,key.source,fixtureSourceGeneration);
    assert(snapshot.named[0].id == new && snapshot.named[0].strength == 63);
    assert(CsForget(&staged));
    return 0;
}

static unsigned nativeCreditRequests;

static int FixtureNativeReady(const HfMod* mod,HfsKey key)
{
    return mod && key.kind == HF_STATUS_BIND_NATIVE_AREA && key.source == 10 && key.slot == 0;
}

static uint64_t FixtureNativeGeneration(const HfMod* mod,HfsKey key)
{
    return FixtureNativeReady(mod,key) ? fixtureSourceGeneration : 0;
}

static int FixtureNativeStock(HfsKey key,HfStatusSlotChoice* stock)
{
    if (key.source != 10) return 0;
    *stock = (HfStatusSlotChoice){.size=sizeof *stock,.kind=HF_STATUS_SLOT_STOCK,.stock_id=7,.strength=3};
    return 1;
}

static void FixtureWantCredit(void) { ++nativeCreditRequests; }

static int CheckNativeNamed(void)
{
    HfMod author = {"test.author",0,0,0}, editor = {"editor",1,0,0};
    const HfStatusBindingTarget target = {sizeof target,HF_STATUS_BIND_NATIVE_AREA,10,0,0};
    const HfsKey key = {HF_STATUS_BIND_NATIVE_AREA,10,0};
    HfStatusDef def = {.size=sizeof def,.name="mark",.duration=2,.eligible=FixtureNeverApply};
    const HfMod* boot[] = {&author};
    g_csReady = FixtureNativeReady;
    g_csReadyGeneration = FixtureNativeGeneration;
    g_csCanBindNativeArea = FixtureCanDefine;
    g_csNativeStockChoice = FixtureNativeStock;
    g_csStockIdOk = FixtureStock;
    g_csWantNativeCredit = FixtureWantCredit;
    g_csExclusiveMask = 1u << HF_STATUS_BIND_NATIVE_AREA;
    g_modsSettingUp = 1;
    g_callingMod = &author;
    uint32_t id = ApiRegisterStatus(&author,&def);
    assert(id && ApiSetStatusBinding(&author,&target,"test.author:mark",7,0));
    assert(!nativeCreditRequests && CsForget(&author) && !g_cs.bindingCount);
    id = ApiRegisterStatus(&author,&def);
    assert(id && ApiSetStatusBinding(&author,&target,"test.author:mark",7,0));
    g_modsSettingUp = 0;
    assert(CsCommitOwners(NULL,0,boot,1) && nativeCreditRequests == 1);
    HfStatusSlotChoice choice = {.size=sizeof choice,.kind=HF_STATUS_SLOT_EMPTY};
    uint64_t token = ApiPrepareStatusSlot(&editor,&target,&choice,fixtureSourceGeneration,0,0);
    assert(token && ApiFinishStatusBinding(&editor,token,1) == HF_STATUS_SAVE_COMMITTED);
    assert(!CsSnapshot(key.kind,key.source,fixtureSourceGeneration).named[0].id);
    token = ApiPrepareStatusBinding(&editor,&target,"test.author:mark",9,fixtureSourceGeneration,id);
    assert(token && ApiFinishStatusBinding(&editor,token,1) == HF_STATUS_SAVE_COMMITTED && nativeCreditRequests == 2);
    CsSlotSnapshot named = CsSnapshot(key.kind,key.source,fixtureSourceGeneration);
    assert(named.named[0].id == id && named.named[0].strength == 9);
    return 0;
}

static int CheckShadowedNamed(void)
{
    HfMod author = {"test.author", 0, 0, 0}, editor = {"editor", 1, 0, 0};
    const HfStatusBindingTarget target = {sizeof target,HF_STATUS_BIND_HIT,10,0,0};
    const HfsKey key = {HF_STATUS_BIND_HIT,10,0};
    HfStatusSlotChoice choice = {.size=sizeof choice,.kind=HF_STATUS_SLOT_STOCK,.stock_id=7,.strength=3};
    acceptSource = 1;
    g_csReady = FixtureReady;
    g_csReadyGeneration = FixtureSourceGeneration;
    g_csStockIdOk = FixtureStock;
    g_csExclusiveMask = 1u << HF_STATUS_BIND_HIT;
    const uint32_t id = HfsRegister(&g_cs,&author,author.id,"mark","Mark",2);
    assert(id && HfsBind(&g_cs,key,&author,id,2,0));
    const uint64_t token = ApiPrepareStatusSlot(&editor,&target,&choice,fixtureSourceGeneration,0,0);
    assert(token && ApiFinishStatusBinding(&editor,token,1) == HF_STATUS_SAVE_COMMITTED);
    assert(!ApiSetStatusBinding(&editor,&target,"test.author:mark",6,0));
    assert(!ApiPrepareStatusBinding(&editor,&target,"test.author:mark",6,fixtureSourceGeneration,id));
    assert(!ApiSetStatusBinding(&editor,&target,NULL,0,0));
    assert(ApiSetStatusBinding(&author,&target,"test.author:mark",15,0));
    const CsSlotSnapshot stock = CsSnapshot(key.kind,key.source,fixtureSourceGeneration);
    assert(stock.stock[0].id == 7 && stock.stock[0].strength == 3 && !stock.named[0].id);
    return 0;
}

int main(int argc,char** argv)
{
    if (argc == 2)
    {
        if (argv[1][0] == 'i') return CheckInitDefault();
        if (argv[1][0] == 'n') return CheckNativeNamed();
        return CheckShadowedNamed();
    }
    g_cs = (HfsState){0};
    HfMod editor = {"editor", 1, 0, 0}, author = {"owner", 0, 0, 0};
    const HfStatusBindingTarget slot = {sizeof slot, HF_STATUS_BIND_HIT, 10, 0, 0};
    const HfsKey key = {HF_STATUS_BIND_HIT,10,0};
    HfStatusSlotChoice choice = {.size = sizeof choice, .kind = HF_STATUS_SLOT_CUSTOM, .strength = 2, .name = "owner:absent"};
    HfStatusSlotValue read = {.size = sizeof read};
    acceptSource = 1;
    g_csReady = FixtureReady;
    g_csReadyGeneration = FixtureSourceGeneration;
    g_csStockIdOk = FixtureStock;
    g_csExclusiveMask = 1u << HF_STATUS_BIND_HIT;
    assert(!ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0));
    uint64_t receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,HF_STATUS_SLOT_REPLAY);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,1) == HF_STATUS_SAVE_COMMITTED);
    assert(ApiGetStatusSlot(&editor,&slot,&read) && (read.flags & HF_STATUS_BIND_UNAVAILABLE) &&
        read.current.kind == HF_STATUS_SLOT_CUSTOM && !strcmp(read.current.name,"owner:absent"));
    CsSlotSnapshot snap = CsSnapshot(key.kind,key.source,fixtureSourceGeneration);
    CsNativePair pair[4] = {{2,1},{7,4},{0,0},{7,8}};
    CsApplyStockPairs(&snap,pair,1);
    assert(pair[0].id == 0 && pair[1].strength == 4 && pair[3].id == 7 && !snap.named[0].id);
    choice = (HfStatusSlotChoice){sizeof choice,HF_STATUS_SLOT_STOCK,7,0,3,{0}};
    receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,1) == HF_STATUS_SAVE_COMMITTED);
    snap = CsSnapshot(key.kind,key.source,fixtureSourceGeneration);
    CsApplyStockPairs(&snap,pair,.25f);
    assert(pair[0].id == 7 && pair[0].strength == .75f && pair[1].strength == 4 && !snap.named[0].id);
    assert(!ApiPrepareStatusSlot(&author,&slot,&choice,fixtureSourceGeneration,0,0));
    choice.strength = 0;
    receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,1) == HF_STATUS_SAVE_COMMITTED &&
        "a real stock ID with zero buildup is not an empty choice");
    snap = CsSnapshot(key.kind,key.source,fixtureSourceGeneration);
    CsApplyStockPairs(&snap,pair,1);
    assert(pair[0].id == 7 && pair[0].strength == 0);
    choice.strength = NAN;
    assert(!ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0));
    const uint32_t named = HfsRegister(&g_cs,&author,author.id,"mark","Mark",5);
    assert(named && HfsBind(&g_cs,key,&author,named,10,0));
    assert(HfsBind(&g_cs,key,&editor,named,11,1));
    choice = (HfStatusSlotChoice){.size=sizeof choice,.kind=HF_STATUS_SLOT_INHERIT};
    receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,0) == HF_STATUS_SAVE_CANCELLED);
    assert(CsSavedSlotLocked(key) && HfsRead(&g_cs,key,0)->strength == 11);
    receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,1) == HF_STATUS_SAVE_COMMITTED);
    assert(!CsSavedSlotLocked(key) && !g_csSlotCount &&
        ApiGetStatusSlot(&editor,&slot,&read) && !(read.flags & HF_STATUS_BIND_OVERRIDDEN) &&
        read.current.kind == HF_STATUS_SLOT_CUSTOM && read.current.strength == 10 &&
        "reset releases typed slot and same-owner legacy layer");
    assert(CsSnapshot(key.kind,key.source,fixtureSourceGeneration).named[0].id == named);
    choice.kind = HF_STATUS_SLOT_EMPTY;
    receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,0) == HF_STATUS_SAVE_CANCELLED);
    assert(CsSnapshot(key.kind,key.source,fixtureSourceGeneration).named[0].id == named);
    receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,1) == HF_STATUS_SAVE_COMMITTED);
    snap = CsSnapshot(key.kind,key.source,fixtureSourceGeneration);
    CsApplyStockPairs(&snap,pair,1);
    assert(pair[0].id == 0 && !snap.named[0].id);
    for (uint32_t i=1;i<HFS_BINDINGS;++i)
        g_csSlots[i]=(CsSavedSlot){(HfsKey){HF_STATUS_BIND_HIT,10+i,0},&editor,fixtureSourceGeneration,choice};
    g_csSlotCount=HFS_BINDINGS;
    choice.kind=HF_STATUS_SLOT_INHERIT;
    receipt = ApiPrepareStatusSlot(&editor,&slot,&choice,fixtureSourceGeneration,0,0);
    assert(receipt && ApiFinishStatusBinding(&editor,receipt,1) == HF_STATUS_SAVE_COMMITTED);
    assert(g_csSlotCount == HFS_BINDINGS-1 && !CsSavedSlotLocked(key));
    return 0;
}
