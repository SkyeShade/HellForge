#define main prior_loader_fixture
#include "custom_status_loader_fixture.c"
#undef main

static int FixtureStock(uint32_t id) { return id == 7; }

int main(void)
{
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
