#include "../app_internal.h"
#include "../custom_status_binding.h"
#include <algorithm>
#include <cstdio>
#include <cstring>
#include <tuple>

struct HfMod {};
namespace
{
HfMod fixtureMod;
HfApi fixtureApi;
bool ready, removed, refuseSave, refuseCommit, refusePromotion, withholdPayload, withholdDamage;
bool generationMovesDuringPrepare, nativeArea, nativeGenerationMissing, readyBeam, readyArc, readySpray;
uint32_t appliedPayload = 19, beamDamage = 7, arcDamage = 7, sprayDamage = 7, sprayProjectile = 0;
constexpr uint32_t BEAM_ROUTE = 5, ARC_ROUTE = 6, SPRAY_ROUTE = 7;
constexpr uint64_t STOCK_SPRAY = 0xfe00112233445566ull, COPIED_SPRAY = 0xfe00112233445567ull;
uint32_t writeKind, writeSlot;
uint64_t writeSource;
unsigned calls, legacyCalls, cancelled;
uint64_t reserved, sourceGeneration = 601;
uint32_t definition = 11;
HfStatusBindingTarget preparedKey{};
HfStatusSlotChoice preparedChoice{}, writtenChoice{};
std::string preparedName;
float preparedStrength, writtenStrength;
std::string selection;
const catalog::Row* collapsedPayload;
bool emptyStockFixture, unavailableJoinedFixture, earlyJoinedFixture, referenceFixture;
std::map<const catalog::Row*, editorapp::RowView> referenceValues;
std::map<const catalog::Row*, editorapp::LiveState> badgeLive;
using BadgeKey = std::tuple<uint32_t, uint64_t, uint32_t>;
std::map<BadgeKey, std::string> badgeAuthors;
bool badgeFixture, badgeDormant, badgePlayer;
unsigned badgeReads, badgeProofReads;
customstatus::Overrides saved;
}

namespace editorapp
{
Host g_host;
catalog::Catalog g_catalog;
Picker g_picker;
std::map<const Row*, Pend> g_pending;
std::map<const Row*, std::string> g_errors;
bool g_hostStats;
unsigned g_markVersion, g_errorsVersion;

void ReadSession() {}
std::vector<Item> ItemsForStatusPreset(const Object* object, bool proposed)
{
    if (!collapsedPayload || collapsedPayload->object != object) return {};
    Item anchor; anchor.row = collapsedPayload;
    std::vector<Item> projection{anchor};
    AttachStatusSelectors(projection, object, proposed);
    return projection;
}
void InvalidateStatusAuthorMarks() {}
LiveState& Live(const Row* row, bool, bool) { return badgeLive[row]; }
void PickerFill() {}
void PickerSelect(double, const std::optional<std::string>&) {}
uint32_t ExplosionDamage(uint32_t) { return 7; }
bool ReadSetting(const char* component, uint64_t source, uint16_t offset, uint32_t, double* out)
{
    if (!std::strcmp(component, "BeamSettings") && (source == 16 || source == 31) && offset == 12)
    { *out = beamDamage; return true; }
    if (!std::strcmp(component, "ArcSettings") && source == 16 && offset == 36)
    { *out = arcDamage; return true; }
    if (!std::strcmp(component, "SprayWeaponComponentData"))
    {
        if (source != STOCK_SPRAY && source != COPIED_SPRAY) return false;
        if (offset == 0xc4) { *out = sprayProjectile; return true; }
        if (offset == 0xc8) { *out = sprayDamage; return true; }
        return false;
    }
    if (!std::strcmp(component, "ProjectileSettings") && offset == 60) ++badgeProofReads;
    const bool isPayload = offset == 144 || offset == 156;
    if ((!std::strcmp(component, "ExplosionSettings") && withholdDamage) || (isPayload && withholdPayload)) return false;
    *out = isPayload ? appliedPayload : 7;
    return true;
}
const Pend* PendingOf(const Row* row)
{
    const auto found = g_pending.find(row);
    return found == g_pending.end() ? nullptr : &found->second;
}
std::string Lower(std::string input) { for (char& c : input) c = (char)tolower((unsigned char)c); return input; }
std::string RefLabel(const Row*,double v) { return v==0 ? "Empty" : v==11 ? "Stock guard" : "Other"; }
RowView ViewOf(const Row* row, bool pending)
{
    if (IsCustomStatusRow(row)) return CustomStatusView(row, pending);
    RowView value;
    value.has = true;
    value.value = row->pick.empty() ? 4 : emptyStockFixture ? 0 : 11;
    if (auto reference = referenceValues.find(row); reference != referenceValues.end())
        value = reference->second;
    if (pending)
        if (const auto* draft = PendingOf(row)) { value.value = draft->value; value.source = STAGED; }
    return value;
}
customstatus::SaveResult SaveCustomStatusSettings(const customstatus::Overrides& values, uint64_t receipt)
{
    return customstatus::CommitPreparedSelection(receipt, []() { return !refuseSave; }, [](uint64_t token, bool prepared) {
        return customstatus::FinishBinding(g_host.api, g_host.mod, token, prepared);
    }, [&]() {
        if (refusePromotion) return false;
        saved = values;
        return true;
    });
}
}

static bool Check(bool good, const char* message)
{
    if (!good) std::fprintf(stderr, "FAIL custom status routes: %s\n", message);
    return good;
}

static bool CheckPickerCurrent()
{
    using namespace editorapp;
    std::vector<PickEntry> options{
        {false, 11, "Stock", {}, {}, {}},
        {false, 11, "Duplicate stock", {}, {}, {}},
        {true, 0, "Mods", {}, {}, {}},
        {false, 0, "Amber", {}, {}, {}, std::string("fixture.beta:ward")},
        {false, 0, "Restore", {}, {}, {}, {}, true}
    };
    return Check(PickerCurrentIndex(options, 11, {}) == 0 &&
        PickerCurrentIndex(options, 11, std::string("fixture.beta:ward")) == 3 &&
        PickerCurrentIndex(options, 0, {}) < 0 && PickerCurrentIndex(options, 14, {}) < 0,
        "Only the effective stock or custom option gets CURRENT, with no duplicate, reset or missing option marked");
}

static bool CheckStatusWriteOrder(const catalog::Row* blast, const catalog::Row* field)
{
    using namespace editorapp;
    using customstatus::SlotChoice;
    const Pend filled{0, false, customstatus::Override{"fixture.beta:ward", 2, SlotChoice::Custom}};
    const Pend emptied{0, false, customstatus::Override{{}, 0, SlotChoice::Empty}};
    const Pend reset{0, true};
    return Check(catalog::StatusSlotOrder(1, false) < catalog::StatusSlotOrder(2, false) &&
        catalog::StatusSlotOrder(2, false) < catalog::StatusSlotOrder(4, true) &&
        catalog::StatusSlotOrder(4, true) < catalog::StatusSlotOrder(1, true) &&
        PresetStatusOrder(blast, *filled.status) == PendingStatusOrder(blast, filled) &&
        PresetStatusOrder(blast, *emptied.status) == PendingStatusOrder(blast, emptied) &&
        PendingStatusOrder(blast, reset) == PendingStatusOrder(blast, filled) &&
        PendingStatusOrder(field, filled) == PendingStatusOrder(field, emptied),
        "Preset and Apply share fill/clear ranks, assign resets by their base, and leave native areas independent");
}

static int Get(HfMod*, const HfStatusBindingTarget* target, HfStatusBindingValue* value)
{
    if (badgeFixture)
    {
        ++badgeReads;
        if (badgeDormant) return 1;
        value->source_generation = sourceGeneration;
        value->flags = HF_STATUS_BIND_READY;
        const auto binding = badgeAuthors.find({target->kind, target->source, target->slot});
        if (binding != badgeAuthors.end())
        {
            std::strcpy(value->base, binding->second.c_str());
            value->base_strength = 1;
        }
        if (badgePlayer)
        {
            std::strcpy(value->current, "fixture.beta:ward");
            value->current_strength = 2;
            value->flags |= HF_STATUS_BIND_OVERRIDDEN;
        }
        return 1;
    }
    if (target->kind >= BEAM_ROUTE)
    {
        const bool known = (readyBeam && target->kind == BEAM_ROUTE && (target->source == 16 || target->source == 31)) ||
            (readyArc && target->kind == ARC_ROUTE && target->source == 16) ||
            (readySpray && target->kind == SPRAY_ROUTE && (target->source == STOCK_SPRAY || target->source == COPIED_SPRAY));
        if (known && target->slot == 1) { value->flags = HF_STATUS_BIND_READY; value->source_generation = sourceGeneration; }
        return 1;
    }
    if (target->slot != 1 || (target->source != 19 && target->source != 20 &&
        target->source != 425 && target->source != 426)) return 1;
    if (target->kind == HF_STATUS_BIND_AREA || !ready ||
        (target->kind == HF_STATUS_BIND_NATIVE_AREA && (!nativeArea || target->source == 20))) return 1;
    value->flags |= HF_STATUS_BIND_READY;
    value->source_generation = target->kind == HF_STATUS_BIND_NATIVE_AREA && nativeGenerationMissing ? 0 : sourceGeneration;
    if (target->kind == HF_STATUS_BIND_HIT && !referenceFixture)
    {
        std::strcpy(value->base, "fixture.alpha:ward");
        value->base_strength = 20;
    }
    if (unavailableJoinedFixture && target->kind == HF_STATUS_BIND_HIT)
    {
        value->flags |= HF_STATUS_BIND_OVERRIDDEN | HF_STATUS_BIND_UNAVAILABLE;
        std::strcpy(value->unavailable, "fixture.gone:ward");
    }
    else if (removed && target->kind == HF_STATUS_BIND_NATIVE_AREA)
    {
        value->flags |= HF_STATUS_BIND_OVERRIDDEN | HF_STATUS_BIND_UNAVAILABLE;
        std::strcpy(value->unavailable, "fixture.gone:ward");
    }
    else if (target->kind == writeKind && target->source == writeSource && target->slot == writeSlot && selection != "(reset)")
    {
        value->flags |= HF_STATUS_BIND_OVERRIDDEN;
        std::strcpy(value->current, selection.c_str());
        value->current_strength = writtenStrength;
    }
    return 1;
}

static uint64_t Prepare(HfMod*, const HfStatusBindingTarget* target, const char* name, float strength, uint64_t generation, uint32_t chosen)
{
    if (generationMovesDuringPrepare) { sourceGeneration++; generationMovesDuringPrepare = false; }
    uint32_t expected = name && *name ? (!std::strcmp(name, "fixture.alpha:ward") ? definition : 12) : 0;
    if (reserved || !ready || target->slot != 1 || generation != sourceGeneration || chosen != expected) return 0;
    preparedChoice = {};
    preparedKey = *target;
    preparedName = name ? name : "(reset)";
    preparedStrength = strength;
    return reserved = 19;
}

static uint32_t Finish(HfMod*, uint64_t receipt, int prepared)
{
    if (!reserved || receipt != reserved) return HF_STATUS_SAVE_INVALID;
    reserved = 0;
    if (!prepared) { cancelled++; return HF_STATUS_SAVE_CANCELLED; }
    if (refuseCommit) return HF_STATUS_SAVE_STALE;
    writeKind = preparedKey.kind;
    writeSlot = preparedKey.slot;
    writeSource = preparedKey.source;
    selection = preparedName;
    writtenStrength = preparedStrength;
    writtenChoice = preparedChoice;
    calls++;
    return HF_STATUS_SAVE_COMMITTED;
}

static HfStatusSlotChoice ChoiceFromName(const char* name, float strength)
{
    HfStatusSlotChoice out{sizeof out, *name ? HF_STATUS_SLOT_CUSTOM : HF_STATUS_SLOT_INHERIT, 0, 0, strength, {}};
    std::strcpy(out.name, name);
    return out;
}

static bool mixedNativeFixture;
static uint64_t standaloneField;
static int GetSlot(HfMod* mod, const HfStatusBindingTarget* key, HfStatusSlotValue* value)
{
    if (standaloneField && key->source == standaloneField && key->kind == HF_STATUS_BIND_NATIVE_AREA && key->slot < 4)
    {
        value->flags = HF_STATUS_BIND_READY;
        value->source_generation = sourceGeneration;
        value->base = value->current = {sizeof value->current, HF_STATUS_SLOT_EMPTY, 0, 0, 0, {}};
        if (!key->slot) value->base = value->current = ChoiceFromName("fixture.alpha:ward", 1.f);
        if (writeKind == key->kind && writeSource == key->source && writeSlot == key->slot &&
            writtenChoice.size && writtenChoice.kind != HF_STATUS_SLOT_INHERIT)
        { value->current = writtenChoice; value->flags |= HF_STATUS_BIND_OVERRIDDEN; }
        return 1;
    }
    if (key->kind==HF_STATUS_BIND_NATIVE_AREA)
    {
        if (!mixedNativeFixture || key->source!=426) return 0;
        value->flags=HF_STATUS_BIND_READY;
        value->source_generation=sourceGeneration;
        value->current=value->base={sizeof value->current,HF_STATUS_SLOT_STOCK,11,0,42.f,{}};
        return 1;
    }
    HfStatusBindingValue base{};
    base.size = sizeof base;
    if (!Get(mod, key, &base)) return 0;
    if (earlyJoinedFixture && ready && key->kind == HF_STATUS_BIND_HIT && key->source == 19 && key->slot == 0)
    {
        base.flags = HF_STATUS_BIND_READY;
        base.source_generation = sourceGeneration;
    }
    value->flags = base.flags;
    value->source_generation = base.source_generation;
    value->current = ChoiceFromName(*base.unavailable ? base.unavailable : base.current,
        *base.unavailable ? 1.f : base.current_strength);
    value->base = ChoiceFromName(base.base, base.base_strength);
    if (key->kind == writeKind && key->source == writeSource && key->slot == writeSlot && writtenChoice.size)
    {
        value->flags |= HF_STATUS_BIND_OVERRIDDEN;
        value->current = writtenChoice;
        if (writtenChoice.kind == HF_STATUS_SLOT_INHERIT) value->current = value->base;
    }
    return 1;
}

static uint64_t PrepareSlot(HfMod* mod, const HfStatusBindingTarget* target, const HfStatusSlotChoice* choice,
    uint64_t generation, uint32_t chosen, uint32_t options)
{
    const bool missingReplay = options == HF_STATUS_SLOT_REPLAY && choice->kind == HF_STATUS_SLOT_CUSTOM && !chosen;
    uint64_t result = Prepare(mod, target, missingReplay ? nullptr : choice->kind == HF_STATUS_SLOT_INHERIT ? nullptr :
        choice->name, choice->strength, generation, chosen);
    if (result) preparedChoice = *choice;
    return result;
}

static int LegacySet(HfMod*, const HfStatusBindingTarget*, const char*, float, uint32_t)
{
    legacyCalls++;
    return 0;
}

static HfContent Named(const char* owner, const char* name, uint64_t id)
{
    HfContent item{};
    item.size = sizeof item;
    item.kind = HF_KIND_CUSTOM_STATUS;
    item.id = id;
    item.name = name;
    item.mod = owner;
    item.title = "Ward";
    return item;
}

static bool JoinedSlotLayout()
{
    using namespace editorapp;
    auto amber = Named("fixture.amber", "fixture.amber:mark", 12);
    amber.title = "Amber Mark";
    SyncCustomStatusContent({amber});
    ready = true;
    emptyStockFixture = true;
    Object page;
    page.category = "projectiles";
    Row owner, slot, strength, unrelated;
    owner.component = "ProjectileSettings"; owner.ref = 19;
    slot.label = "Status 2"; slot.pick = "status"; slot.ref = 7; slot.component = "DamageInfo";
    slot.slot = 2; slot.type = HF_TYPE_U32; slot.offset = 52; slot.applies = "now"; slot.object = &page;
    strength = slot;
    strength.label = "Status 2 strength"; strength.pick.clear(); strength.offset = 56; strength.type = HF_TYPE_F32;
    unrelated.label = "Unrelated stock field";
    page.rows = {&owner, &slot, &strength, &unrelated};
    g_catalog.bySetting["DamageInfo\t7\t52"] = &slot;
    g_catalog.bySetting["DamageInfo\t7\t56"] = &strength;
    Item type, stockStrength, separate;
    type.row = &slot; stockStrength.row = &strength; separate.row = &unrelated;
    const std::vector<Item> original{type, separate, stockStrength};
    auto show = [&]() {
        auto view = original;
        AttachStatusSelectors(view, &page);
        GroupJoinedStatusRows(view, &page);
        return view;
    };
    auto shown = show();
    if (!Check(shown.size() == 2 && shown[0].namedStatus && shown[1].row == &unrelated,
        "An empty mixed slot shows no strength or extra control")) return false;
    auto* named = shown[0].namedStatus;
    const unsigned before = calls;
    if (!Check(StageCustomStatus(named, "fixture.amber:mark"), "stage Amber Mark through the joined chooser")) return false;
    shown = show();
    bool ok = Check(shown.size() == 3 && shown[0].row == &slot && shown[0].namedStatus == named &&
        IsCustomStatusRow(shown[1].row) && !CustomStatusEffectRow(shown[1].row) && shown[2].row == &unrelated,
        "Staged Amber Mark replaces the empty stock strength adjacent to the original chooser");
    ok &= Check(calls == before && !g_pending.count(&slot) && !g_pending.count(&strength) &&
        ReadJoinedStatus(&slot, named).NamedOnly() && shown[1].faceLabel == "Status 2 strength" &&
        CustomStatusLabel(named, *ViewOf(named).status) == "Amber Mark" && JoinedStatusRevertRow(shown[0]) == named,
        "Named-only value and revert use the selected Amber Mark without staging or writing native data");
    g_picker.row = &slot; g_picker.namedStatus = named;
    ok &= Check(PickerCurrentStatusView().status == std::optional<std::string>{"fixture.amber:mark"},
        "Opening the existing joined picker selects the named-only value by mod identity");
    g_picker = {};
    emptyStockFixture = false;
    shown = show();
    ok &= Check(shown.size() == 3 && IsCustomStatusRow(shown[1].row) &&
        shown[1].faceLabel == "Status 2 strength" && shown[2].row == &unrelated &&
        ReadJoinedStatus(&slot, named).NamedOnly(),
        "One selected status exposes one matching strength even over a nonempty legacy stock baseline");
    ok &= Check(StockStatusDurationId(&slot, nullptr) == 11 && !StockStatusDurationId(&slot, named),
        "The vanilla status still projects its own duration, but a Custom replacement cannot project the old stock duration");
    ok &= Check(JoinedStatusRevertRow(shown[0]) == named, "Undo addresses the only staged named layer even when stock is selected");
    g_pending[&slot] = {0, false};
    auto emptiedStock = show();
    ok &= Check(ReadJoinedStatus(&slot, named).NamedOnly() && JoinedStatusRevertRow(emptiedStock[0]) == named &&
        g_pending.count(CustomStatusEffectFor(named)) && emptiedStock.size() == 3,
        "Revert targets the single mixed choice, not a coincident shared native edit");
    g_pending.erase(&slot);
    if (shown.size() == 3)
        ok &= Check(StageCustomStatusStrength(shown[1].row, 3.5) &&
            ViewOf(shown[1].row).value == 3.5 && !g_pending.count(&strength), "Custom strength stages only the exact source slot");
    ok &= Check(StageStockStatus(named, 12) && ViewOf(named).value == 12 && !ViewOf(named).status &&
        g_pending.count(CustomStatusEffectFor(named)) && g_pending.at(CustomStatusEffectFor(named)).status->choice == customstatus::SlotChoice::Stock &&
        show().size() == 3 && !g_pending.count(&slot), "Stock replaces Custom without writing the shared row");
    ok &= Check(StockStatusDurationId(&slot, named) == 12, "A stock replacement projects only its own duration");
    ok &= Check(StageStockStatus(named, 0) && show().size() == 2 && !g_pending.count(&slot) &&
        g_pending.count(CustomStatusEffectFor(named)) && g_pending.at(CustomStatusEffectFor(named)).status->choice == customstatus::SlotChoice::Empty,
        "Empty replaces Stock without revealing or altering the old numeric baseline");
    ok &= Check(!StockStatusDurationId(&slot, named), "An empty mixed slot has no stock duration to edit");
    g_pending.clear();
    emptyStockFixture = true;
    unavailableJoinedFixture = true;
    shown = show();
    ok &= Check(shown.size() == 2 && ReadJoinedStatus(&slot, named).NamedOnly() &&
        CustomStatusLabel(named, *ViewOf(named).status) == "Unavailable: fixture.gone:ward",
        "An unavailable selection stays visible without a fake or locked strength field");
    unavailableJoinedFixture = false;
    emptyStockFixture = false;
    std::vector<Item> aliases;
    AddCustomStatusRows(aliases, &page, 0, "", customstatus::Delivery::Splash, 20);
    if (!Check(!aliases.empty() && StageCustomStatus(aliases[0].row, "fixture.amber:mark") &&
        StageCustomStatus(named, "fixture.amber:mark"), "stage separate named bindings sharing physical stock bytes")) return false;
    Item first = type, second = type;
    first.namedStatus = named; second.namedStatus = aliases[0].row;
    auto sameStock = std::vector<Item>{first, second, stockStrength};
    GroupJoinedStatusRows(sameStock, &page);
    ok &= Check(sameStock.size() == 4 && IsCustomStatusRow(sameStock[1].row) && IsCustomStatusRow(sameStock[3].row) &&
        CustomStatusEffectFor(sameStock[1].row) != CustomStatusEffectFor(sameStock[3].row),
        "Two exact mod scopes keep their own one adjacent strength without duplicating shared damage");
    ok &= Check(StatusChooserIndex(sameStock, CustomStatusEffectFor(named)) == 0 &&
        StatusChooserIndex(sameStock, CustomStatusEffectFor(aliases[0].row)) == 2 &&
        StatusChooserIndex(std::vector<Item>{first}, CustomStatusEffectFor(aliases[0].row)) < 0,
        "Changes or errors reveal only the matching source, delivery, and slot, not the native row or an unseen alias");
    ready = false;
    ok &= Check(StatusChooserIndex(sameStock, named) < 0, "A stale binding cannot focus a previously projected chooser");
    ready = true;
    stockStrength.prefix = "Another group's own row";
    auto separateGroup = std::vector<Item>{first, separate, stockStrength};
    GroupJoinedStatusRows(separateGroup, &page);
    ok &= Check(separateGroup.size() == 4 && IsCustomStatusRow(separateGroup[1].row) &&
        separateGroup[3].row == &strength && separateGroup[3].prefix == stockStrength.prefix,
        "A separately owned native strength stays in its own group without a duplicate");
    g_pending.clear();
    earlyJoinedFixture = true;
    emptyStockFixture = true;
    Row early = slot;
    early.offset = 44; early.slot = 1;
    g_catalog.bySetting["DamageInfo\t7\t44"] = &early;
    std::vector<Item> sequence;
    AddCustomStatusRows(sequence, &page, 0, "", customstatus::Delivery::Hit, 19);
    if (!Check(sequence.size() >= 2 && StageCustomStatus(sequence.front().row, "fixture.amber:mark") &&
        MixedStatusOrder(named, false) && StageStockStatus(named, 11) &&
        !MixedStatusOrder(sequence.front().row, true) && !g_pending.count(&slot),
        "A Custom in first slot occupies it logically and permits a Stock in the next slot")) return false;
    g_catalog.bySetting.erase("DamageInfo\t7\t44");
    g_pending.clear();
    earlyJoinedFixture = false;
    emptyStockFixture = false;
    ready = false;
    shown = show();
    ok &= Check(shown.size() == 3 && !shown[0].namedStatus && shown[2].row == &strength,
        "Non-ready routes keep the same original native controls");
    return ok;
}

static bool StatusReferenceParity()
{
    using namespace editorapp;
    using customstatus::Delivery;
    auto amber = Named("fixture.amber", "fixture.amber:mark", 12);
    auto cyan = Named("fixture.alpha", "fixture.alpha:ward", 11);
    amber.title = "Amber Mark"; cyan.title = "Cyan Mark";
    SyncCustomStatusContent({amber, cyan});
    ready = earlyJoinedFixture = referenceFixture = true;
    Object page;
    page.category = "projectiles";
    Row owner;
    owner.component = "ProjectileSettings"; owner.ref = 19;
    Row types[2], strengths[2];
    page.rows = {&owner};
    for (int i = 0; i < 2; ++i)
    {
        auto& slot = types[i];
        slot.pick = "status"; slot.ref = 7; slot.component = "DamageInfo"; slot.slot = i + 1;
        slot.type = HF_TYPE_U32; slot.offset = 44 + 8 * i; slot.applies = "now"; slot.object = &page;
        auto& strength = strengths[i];
        strength = slot;
        strength.pick.clear(); strength.offset += 4; strength.type = HF_TYPE_F32;
        page.rows.push_back(&slot); page.rows.push_back(&strength);
        g_catalog.bySetting["DamageInfo\t7\t" + std::to_string(slot.offset)] = &slot;
        g_catalog.bySetting["DamageInfo\t7\t" + std::to_string(strength.offset)] = &strength;
    }
    referenceValues[&types[0]] = {true, 11, MODDED, true, 12, "fixture.external"};
    referenceValues[&strengths[0]] = {true, 4, MODDED, true, 2, "fixture.external"};
    referenceValues[&types[1]] = {true, 0, GAME, true, 0, {}};
    referenceValues[&strengths[1]] = {true, 0, GAME, true, 0, {}};

    std::vector<Item> shown;
    AddCustomStatusRows(shown, &page, 0, "", Delivery::Hit, 19);
    if (!Check(shown.size() == 3, "Reference fixture opens adjacent slots with one active stock strength")) return false;
    const Row* slot0 = shown[0].row;
    const Row* strength0 = shown[1].row;
    const Row* slot1 = shown[2].row;
    const auto stock = ReadJoinedStatus(&types[0], nullptr).stock;
    const auto joined = ReadJoinedStatus(&types[0], slot0).stock;
    const auto strength = CustomStatusView(strength0, false);
    bool ok = Check(joined.hasBase && joined.base == stock.base && joined.value == stock.value &&
        joined.source == stock.source && joined.holder == stock.holder &&
        strength.hasBase && strength.base == 2 && strength.value == 4 && strength.source == MODDED,
        "Inherited lower-layer references match ordinary F8 after an external stock override: 12/2 beside 11/4");
    ok &= Check(StageStockStatus(slot0, 11) && StageStockStatus(slot1, 0) &&
        StageCustomStatusStrength(strength0, 4) && g_pending.empty(),
        "Confirming the current inherited stock, empty, and buildup does not stage overrides");
    const customstatus::Override exactStock{{}, 4, customstatus::SlotChoice::Stock, 11};
    const customstatus::Override exactEmpty{{}, 0, customstatus::SlotChoice::Empty};
    g_catalog.references["status"].push_back({11, "Stock guard", ""});
    ok &= Check(StagePresetStatus(slot0, exactStock) && PendingOf(CustomStatusEffectFor(slot0)) &&
        StatusPresetMatches(slot0, exactStock, true) && !StatusPresetMatches(slot0, exactStock, false),
        "Preset replay must stage exact Stock, not rely on inherited numeric fields that may change in this batch");
    ok &= Check(StagePresetStatus(slot1, exactEmpty) && PendingOf(CustomStatusEffectFor(slot1)) &&
        StatusPresetMatches(slot1, exactEmpty, true) && !StatusPresetMatches(slot1, exactEmpty, false),
        "Preset replay must stage explicit Empty rather than inherit a currently empty native slot");
    g_catalog.references.erase("status");
    g_pending.clear();
    ok &= Check(StageCustomStatusStrength(strength0, 0) && PendingOf(CustomStatusEffectFor(slot0)) &&
        PendingOf(CustomStatusEffectFor(slot0))->status->stock == 11 &&
        PendingOf(CustomStatusEffectFor(slot0))->status->strength == 0,
        "A selected stock status can retain its ID with zero buildup");
    g_pending.clear();
    customstatus::Overrides stockZero{{{Delivery::Hit, uint32_t{19}, 0},
        {{}, 0, customstatus::SlotChoice::Stock, 11}}};
    hfjson::Value setting;
    setting.kind = hfjson::Value::Object;
    ok &= Check(customstatus::WriteOverrides(setting, stockZero) &&
        customstatus::ReadOverrides(setting).size() == 1,
        "A zero-buildup stock choice survives a settings round trip");
    HfStatusSlotChoice nativeZero{sizeof nativeZero, HF_STATUS_SLOT_STOCK, 11, 0, 0, {}};
    ok &= Check(customstatus::DecodeSlot(nativeZero).has_value(),
        "The typed API can report Stock at zero buildup after a commit");
    ok &= Check(CustomStatusValueLabel(slot0, joined.value, joined.status) == "Stock guard" &&
        CustomStatusValueLabel(slot0, joined.base, joined.defaultStatus) == "Other",
        "Changes can show the current stock effect and numeric reference by their actual names");
    ok &= Check(StageCustomStatus(slot0, "fixture.amber:mark") && StageCustomStatus(slot1, "fixture.amber:mark"),
        "Set the current custom choice on each independently proven slot");
    shown.clear();
    AddCustomStatusRows(shown, &page, 0, "", Delivery::Hit, 19);
    if (!Check(shown.size() == 4, "Each chosen custom effect has exactly one adjacent strength")) return false;
    const Row* strength1 = shown[3].row;
    const auto custom = ReadJoinedStatus(&types[0], slot0).named;
    const auto customStrength = CustomStatusView(strength0, true);
    const auto zero = CustomStatusView(strength1, true);
    ok &= Check(custom.status == std::optional<std::string>{"fixture.amber:mark"} && custom.hasBase &&
        !custom.defaultStatus && custom.base == 12 && customStrength.hasBase && customStrength.base == 2,
        "Current Amber uses the same exact stock reference without echoing current or changing source");
    ok &= Check(CustomStatusView(slot1, true).hasBase && CustomStatusView(slot1, true).base == 0 &&
        zero.hasBase && zero.base == 0 && zero.has, "An Empty reference has readable zero strength even with custom current");
    referenceValues[&strengths[1]].hasBase = false;
    ok &= Check(!CustomStatusView(strength1, true).hasBase && CustomStatusView(strength1, true).has,
        "A genuinely missing native reference is not invented from a current number");
    referenceFixture = false;
    const auto author = CustomStatusView(slot1, true);
    const auto authorStrength = CustomStatusView(strength1, true);
    ok &= Check(author.defaultStatus == std::optional<std::string>{"fixture.alpha:ward"} &&
        authorStrength.hasBase && authorStrength.base == 20,
        "The lower-layer author reference remains Cyan and its own strength when one exists");
    g_pending.clear();
    referenceValues.clear();
    earlyJoinedFixture = ready = false;
    return ok;
}

static bool StatusAuthorBadge()
{
    using namespace editorapp;
    constexpr uint32_t direct = HF_STATUS_BIND_HIT, splash = HF_STATUS_BIND_SPLASH, area = HF_STATUS_BIND_AREA;
    const char* cyan = "fixture.alpha:ward";
    auto copied = Named("fixture.copy", "fixture.copy:round", 425);
    copied.kind = HF_KIND_PROJECTILE;
    SyncCustomStatusContent({Named("fixture.alpha", cyan, 11), Named("fixture.beta", "fixture.beta:ward", 12), copied});
    badgeFixture = true;
    writtenChoice = {};
    Object weapon, neighbor, explosion, beam, arc;
    g_catalog.objects.push_back(std::make_unique<Object>());
    Object& spray = *g_catalog.objects.back();
    weapon.id = "weapons/author-fixture"; weapon.category = neighbor.category = "primary";
    neighbor.id = "weapons/unrelated-fixture"; explosion.category = "explosions";
    auto status = [](Object& page) {
        Row r; r.object = &page; r.category = "weapons"; r.target = page.id; r.pick = "status"; r.slots = "damage.";
        r.ref = 7; r.component = "DamageInfo"; r.offset = 44; r.slot = 1; r.type = HF_TYPE_U32; r.applies = "now";
        return r;
    };
    Row stock = status(weapon), other = status(neighbor), ownRound, otherRound, ammo, otherAmmo, payload;
    g_catalog.bySetting["DamageInfo\t7\t44"] = &stock;
    auto setRound = [&](Object& page, Row& round, Row& pick, Row& slot, uint64_t id) {
        pick = slot; pick.pick = "projectile"; pick.key = "attack.primary.projectile";
        round = slot; round.pick.clear(); round.key = "projectile.velocity"; round.fires = pick.key;
        round.component = "ProjectileSettings"; round.offset = 32; round.ref = id;
        page.rows = {&pick, &round, &slot};
        g_catalog.byEntry["weapons\t" + page.id + "\t" + pick.key] = &pick;
        badgeLive[&pick] = {true, (double)id, (double)id, {}, 0};
    };
    setRound(weapon, ownRound, ammo, stock, 19);
    setRound(neighbor, otherRound, otherAmmo, other, 20);
    StatusAuthorMemo memo;
    auto mark = [&](const Object& o) { memo.clear(); return HasStatusAuthor(o, memo); };
    bool ok = Check(!mark(weapon), "Registration alone (no author binding) cannot give the weapon a mod badge");
    badgePlayer = true;
    ok &= Check(!mark(weapon), "An editor-only choice is not a mod holder");
    badgeAuthors[{direct, 19, 0}] = cyan;
    ok &= Check(mark(weapon) && !mark(neighbor), "An authored lower layer marks only its current source, even with an editor choice");
    mark(weapon);
    const auto before = badgeReads, proofBefore = badgeProofReads;
    ok &= Check(HasStatusAuthor(weapon, memo) && before == badgeReads && proofBefore == badgeProofReads,
        "An identical exact-source read and proof are both shared within a scan");
    badgeDormant = true;
    ok &= Check(!mark(weapon), "An authored but dormant receipt cannot mark the page");
    badgeDormant = false; badgePlayer = false;
    badgeAuthors[{direct, 19, 0}] = "fixture.missing:ward";
    ok &= Check(!mark(weapon), "An unavailable author definition does not mark the page");
    badgeAuthors[{direct, 19, 0}] = cyan;
    badgeLive[&ammo].now = 425;
    ok &= Check(!mark(weapon), "The original projectile does not mark a weapon firing a different installed copy");
    badgeAuthors[{direct, 425, 0}] = cyan;
    ok &= Check(mark(weapon) && !mark(neighbor), "The exact installed copied source can mark its consuming weapon");
    badgeLive[&ammo].read = false;
    ok &= Check(!mark(weapon), "An unreadable installed ammo choice cannot fall back to catalogue stock");

    badgeAuthors.clear();
    payload = stock; payload.pick = "explosion"; payload.component = "ProjectileSettings"; payload.ref = 19; payload.offset = 144;
    payload.applies = "now"; weapon.rows = {&payload};
    appliedPayload = 19;
    badgeAuthors[{splash, 19, 0}] = cyan;
    ok &= Check(mark(weapon), "An exact applied inline explosion can contribute its blast author");
    appliedPayload = 20;
    ok &= Check(!mark(weapon), "A replaced payload never inherits the old explosion's mark");
    badgeAuthors[{HF_STATUS_BIND_NATIVE_AREA, 20, 0}] = cyan;
    ok &= Check(mark(weapon), "A ready native lingering author marks the currently linked payload");
    badgeAuthors.clear(); badgeAuthors[{area, 20, 0}] = cyan;
    ok &= Check(!mark(weapon), "A reserved area choice cannot masquerade as a native author");
    badgeAuthors.clear(); badgeAuthors[{HF_STATUS_BIND_NATIVE_AREA, 20, 0}] = cyan;
    Row explosionSource;
    explosionSource.object = &explosion; explosionSource.component = "ExplosionSettings"; explosionSource.ref = 20;
    explosion.rows = {&explosionSource};
    ok &= Check(mark(explosion), "The source explosion page itself gets its own category mark");
    explosion.visible = false;
    ok &= Check(!mark(explosion), "An invisible retired source page cannot contribute a mark");

    badgeAuthors.clear();
    beam.id = "weapons/beam-badge"; arc.id = "weapons/arc-badge"; spray.id = "weapons/spray-badge";
    auto b = status(beam), a = status(arc), sw = status(spray), bAnchor = b, aAnchor = a, sAnchor = sw;
    bAnchor.key = "beam.radius"; bAnchor.component = "BeamSettings"; bAnchor.offset = 4; bAnchor.ref = 16;
    aAnchor.key = "arc.velocity"; aAnchor.component = "ArcSettings"; aAnchor.offset = 4; aAnchor.ref = 16;
    sAnchor.key = "weapon.ergonomics"; sAnchor.component = "WeaponDataComponentData"; sAnchor.ref = STOCK_SPRAY;
    beam.rows = {&b, &bAnchor}; arc.rows = {&a, &aAnchor}; spray.rows = {&sw, &sAnchor};
    SyncCustomStatusContent({Named("fixture.alpha", cyan, 11), Named("fixture.beta", "fixture.beta:ward", 12), copied});
    beamDamage = arcDamage = sprayDamage = 7; sprayProjectile = 0;
    badgeAuthors[{BEAM_ROUTE, 16, 0}] = cyan;
    ok &= Check(mark(beam) && !mark(arc) && !mark(spray), "A shared damage row cannot leak a beam author into arc or spray");
    badgeAuthors[{ARC_ROUTE, 16, 0}] = cyan;
    badgeAuthors[{SPRAY_ROUTE, STOCK_SPRAY, 0}] = cyan;
    ok &= Check(mark(arc), "Arc keeps the author of its exact typed source");
    ok &= Check(mark(spray), "Spray keeps the author of its exact full-width owner");
    Row arcRound, arcAmmo;
    setRound(arc, arcRound, arcAmmo, a, 19);
    aAnchor.key = "arc.primary_impact_arc.velocity";
    a.slots = "damage.primary_impact_arc.";
    a.fires = arcAmmo.key;
    arc.rows.push_back(&aAnchor);
    ok &= Check(mark(arc), "The currently installed primary projectile can carry its linked arc author");
    badgeLive[&arcAmmo].now = 425;
    ok &= Check(!mark(arc), "A projectile swap cannot retain the old projectile's impact-arc author badge");
    sprayProjectile = 7;
    ok &= Check(!mark(spray), "A projectile-backed spray cannot be inferred to use the spray contact route");
    badgeFixture = false;
    g_catalog.objects.pop_back();
    return ok;
}

static bool CopiedExplosionBrowse()
{
    using namespace editorapp;
    using customstatus::Delivery;
    auto model = std::make_unique<Object>();
    model->category = "explosions";
    model->name = "Fixture detonation";
    model->id = "explosions/" + model->name;
    Row& donor = g_catalog.rows.emplace_back();
    donor.object = model.get(); donor.component = "ExplosionSettings"; donor.ref = 175;
    donor.key = "explosion.inner_radius"; donor.offset = 16; donor.type = HF_TYPE_F32;
    model->page.push_back({"Explosion", "c|explosion", "", true, false, {{"Blast", "p|blast", "", false, {&donor}}}});
    model->rows = {&donor};
    g_catalog.objects.push_back(std::move(model));
    auto copy = Named("fixture.lab", "fixture.lab:cyan_field", 423);
    copy.kind = HF_KIND_EXPLOSION; copy.base = 175; copy.title = nullptr;
    auto refresh = [&](bool active) {
        std::vector<HfContent> all{Named("fixture.alpha", "fixture.alpha:ward", definition)};
        standaloneField = active ? copy.id : 0;
        if (active) all.push_back(copy);
        g_catalog.SyncModExplosions(all);
        SyncCustomStatusContent(all);
    };
    refresh(true);
    auto pages = g_catalog.Of("explosions");
    auto match = std::find_if(pages.begin(), pages.end(), [](const Object* p) { return p->name == "cyan_field"; });
    if (!Check(match != pages.end(), "Browse > Explosions must list the installed standalone field by its registered name")) return false;
    Object* page = *match;
    if (!Check(page->rows.size() == 1 && page->rows[0]->ref == copy.id && donor.ref == 175 &&
        page->search.find(copy.name) != std::string::npos, "Copied explosion owns a searchable exact source, not its donor's settings")) return false;
    ready = nativeArea = true; withholdDamage = true; removed = mixedNativeFixture = false;
    g_pending.clear();
    collapsedPayload = page->rows.front();
    Row grenade;
    grenade.pick = "explosion"; grenade.component = "ExplosiveComponentData"; grenade.type = HF_TYPE_U32;
    grenade.category = "throwables"; grenade.target = "G-12 High Explosive";
    grenade.key = "throwable.explosion"; grenade.ref = 57; grenade.offset = 36;
    const auto identity = ExplosionSelectionName(&grenade, copy.id);
    double value = 0;
    if (!Check(identity == copy.name && ResolveExplosionSelection(&grenade, 175, {}, &value) && value == 175,
        "A copied target is recorded by declaration; stock is numeric")) return false;
    const customstatus::Target key{Delivery::NativeArea, std::string(copy.name), 1};
    auto* chooser = StatusPresetRow(page, key);
    for (uint32_t slot = 0; slot < 4; ++slot)
        if (!Check(StatusPresetRow(page, {Delivery::NativeArea, std::string(copy.name), slot}) != nullptr,
            "An admitted standalone field offers each of its four independent native slots")) return false;
    if (!Check(chooser && StageCustomStatus(chooser, "fixture.alpha:ward"), "Stock-free field projects a writable native slot without a linked projectile")) return false;
    const auto edit = g_pending.at(CustomStatusEffectFor(chooser));
    g_pending.clear();
    if (!Check(ApplyCustomStatus(chooser, edit) && writeSource == copy.id && writeKind == HF_STATUS_BIND_NATIVE_AREA &&
        SavedStatusOverrides(page).count(key), "Applied native choice is included in this standalone item's preset")) return false;
    const auto savedPreset = SavedStatusOverrides(page);
    if (!Check(savedPreset.size() == 1 && writtenChoice.kind == HF_STATUS_SLOT_CUSTOM && writeSlot == 1,
        "Only the chosen stock-free slot was changed")) return false;
    const auto preset = savedPreset.at(key);
    std::vector<Item> folded;
    AttachStatusSelectors(folded, page);
    const auto resetRows = CustomStatusSavedRows(page);
    if (!Check(folded.empty() && resetRows.size() == 1 && resetRows.front() == chooser &&
        ApplyCustomStatus(chooser, Pend{0, true, {}, chooser, CustomStatusResetStamp(chooser)}) &&
        !SavedStatusOverrides(page).count(key), "A collapsed native choice can be reset without exposing extra controls")) return false;
    if (!Check(StagePresetStatus(chooser, preset), "The saved native choice can be recalled on this page")) return false;
    const auto stale = g_pending.at(CustomStatusEffectFor(chooser));
    g_pending.clear(); copy.id = 424; ++sourceGeneration;
    refresh(true);
    if (!Check(page->visible && collapsedPayload->ref == copy.id && !g_catalog.Reference("explosion", 423) &&
        g_catalog.Reference("explosion", 424) && !ApplyCustomStatus(chooser, stale) && StatusPresetRow(page, key) == chooser,
        "Runtime reassignment keeps the qualified preset target but rejects stale edits and retires the old picker value")) return false;
    auto other = copy;
    other.id = 423; other.name = "fixture.other:field"; other.mod = "fixture.other";
    SyncCustomStatusContent({other, copy, Named("fixture.alpha", "fixture.alpha:ward", definition)});
    if (!Check(ResolveExplosionSelection(&grenade, 423, identity, &value) && value == 424 &&
        !ResolveExplosionSelection(&grenade, 423, {}, &value),
        "Recall follows the declaration when another mod takes its old runtime type")) return false;
    hfjson::Value settings;
    settings.kind = hfjson::Value::Object;
    if (!Check(customstatus::WriteOverrides(settings, savedPreset), "Persist the qualified native slot for the next session")) return false;
    LoadCustomStatusSettings(settings);
    refresh(true);
    if (!Check(writeSource == copy.id && writeSlot == 1 && SavedStatusOverrides(page).count(key),
        "A saved standalone choice resolves to the next session's installed copy, not the old numeric handle")) return false;
    refresh(false);
    auto replacement = copy;
    replacement.name = "fixture.other:field"; replacement.mod = "fixture.other";
    SyncCustomStatusContent({replacement});
    if (!Check(!ResolveExplosionSelection(&grenade, 424, identity, &value) &&
        ResolveExplosionSelection(&grenade, 0, replacement.name, &value) && value == 424,
        "A missing declaration is not replaced by a different declaration at the same type")) return false;
    bool ok = Check(!page->visible && !collapsedPayload->ref && !g_catalog.Reference("explosion", 424) && !StatusPresetRow(page, key),
        "Removing the declaration retires the page, its picker value and the native preset target");
    auto slash = copy, foreign = replacement;
    slash.id = 423; slash.name = "fixture/lab/field";
    foreign.name = "foreign.prefix:field";
    g_catalog.SyncModExplosions({slash, foreign});
    SyncCustomStatusContent({slash, foreign});
    for (const auto* legacy : {&slash, &foreign})
    {
        Pend pick{double(legacy->id), false};
        pick.sessionExplosion = SessionExplosionIdentity(&grenade, pick.value);
        ok &= Check(!pick.sessionExplosion.empty() && ResolveStagedExplosion(&grenade, pick, &value) &&
            value == legacy->id && !ResolveExplosionSelection(&grenade, pick.value, {}, &value),
            "SDK full names remain selectable but never become numeric persisted choices");
    }
    Pend stalePick{double(slash.id), false};
    stalePick.sessionExplosion = SessionExplosionIdentity(&grenade, stalePick.value);
    slash.mod = "different.owner";
    g_catalog.SyncModExplosions({slash});
    SyncCustomStatusContent({slash});
    ok &= Check(!ResolveStagedExplosion(&grenade, stalePick, &value), "A stale session pick cannot address a different owner");
    collapsedPayload = nullptr;
    withholdDamage = false;
    return ok;
}

int main()
{
    using namespace editorapp;
    using customstatus::Delivery;
    fixtureApi.size = sizeof fixtureApi;
    fixtureApi.get_status_binding = Get;
    fixtureApi.set_status_binding = LegacySet;
    fixtureApi.prepare_status_binding = Prepare;
    fixtureApi.finish_status_binding = Finish;
    fixtureApi.get_status_slot = GetSlot;
    fixtureApi.prepare_status_slot = PrepareSlot;
    g_host = {&fixtureApi, &fixtureMod, "", "", nullptr, nullptr, nullptr};
    g_catalog.build = "25480438";
    catalog::Object page;
    page.name = "Fixture";
    Row stock, payload;
    stock.pick = "status";
    stock.component = "DamageInfo";
    stock.ref = 7;
    stock.offset = 52;
    stock.slot = 2;
    stock.type = HF_TYPE_U32;
    stock.applies = "now";
    stock.verified = false; /* verified here is live-timing certainty, not the mapped slot type */
    stock.unverified = true;
    stock.shared = true;
    payload.pick = "explosion";
    payload.applies = "now";
    payload.component = "ProjectileSettings";
    payload.ref = 19;
    payload.offset = 144;
    payload.type = HF_TYPE_U32;
    g_catalog.bySetting["DamageInfo\t7\t52"] = &stock;
    SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", 11),
        Named("fixture.beta", "fixture.beta:ward", 12)});

    std::vector<Item> direct, blast, area, swapped;
    AddCustomStatusRows(direct, &page, 0, "", Delivery::Hit, 19);
    bool ok = Check(direct.empty() && calls == 0, "a dormant native readback generates no picker row or writes");
    AddCustomStatusRows(area, &page, 0, "", Delivery::Area, 19, &payload);
    ok &= Check(area.empty(), "A reserved area choice never shows a picker");
    ready = nativeArea = true;
    AddCustomStatusRows(direct, &page, 0, "", Delivery::Hit, 19);
    AddCustomStatusRows(blast, &page, 0, "", Delivery::Splash, 19);
    AddCustomStatusRows(area, &page, 0, "", Delivery::NativeArea, 19, &payload);
    AddCustomStatusRows(swapped, &page, 0, "", Delivery::Splash, 20);
    if (!Check(direct.size() == 1 && blast.size() == 1 && area.size() == 1 && swapped.size() == 1,
        "Only one ready source and slot per context shows up")) return 1;
    ok &= Check(direct[0].row != blast[0].row && blast[0].row != area[0].row && blast[0].row != swapped[0].row,
        "Sharing the same stock damage row never aliases delivery or copied payload");
    ok &= Check(area[0].row->note.find("native targeting") != std::string::npos,
        "An admitted native field explains its unchanged targeting");
    ok &= CheckPickerCurrent();
    ok &= CheckStatusWriteOrder(blast[0].row, area[0].row);
    const Row* linkedNativeView = area[0].row;
    nativeArea = false;
    auto v = CustomStatusView(direct[0].row, false);
    ok &= Check(v.defaultStatus && *v.defaultStatus == "fixture.alpha:ward", "Direct displays the author default");
    std::vector<PickEntry> names;
    FillCustomStatusPicker(blast[0].row, "", names);
    ok &= Check(names.size() == 4 && names[0].label == "Stock guard" && names[0].status && names[0].status->empty() &&
        names[2].label == "Ward" && names[2].status != names[3].status && names[2].note != names[3].note,
        "Same titles retain independent qualified identities even when a handle matches stock");
    {
        Item anchor; anchor.row = &payload;
        std::vector<Item> pageRows{anchor, anchor};
        AttachStatusSelectors(pageRows, &page);
        if (!Check(pageRows.size() == 3 && pageRows.back().row == &stock && pageRows.back().namedStatus,
            "Two identical payloads reuse a single original numeric selector and one scoped binding")) return 1;
        auto* splash = pageRows.back().namedStatus;
        ok &= Check(JoinedStatusRevertRow(pageRows.back()) == &stock,
            "An inherited stock selector reverts the numeric layer rather than an unsaved synthetic field");
        ok &= Check(splash != &stock && StageCustomStatus(splash, "fixture.beta:ward") && !PendingOf(&stock),
            "Choosing a named status never stages shared native damage");
        ok &= Check(JoinedStatusRevertRow(pageRows.back()) == splash,
            "After staging a typed choice, revert targets only that choice");
        g_pending.clear();
        g_pending[&stock] = {0, false};
        ok &= Check(!PendingOf(splash), "Choosing numeric Empty does not clear the named binding");
        g_pending.clear();
        appliedPayload = 20;
        ok &= Check(!StageCustomStatus(splash, "fixture.beta:ward"), "Open picker cannot edit a replaced payload");
        ok &= Check(StatusChooserIndex(pageRows, splash) < 0, "Reveal cannot focus a stale impact selector after its payload changes");
        appliedPayload = 19;
        page.category = "projectiles";
        Row owner; owner.component = "ProjectileSettings"; owner.ref = 19; page.rows = {&owner};
        Item native; native.row = &stock;
        pageRows = {native};
        AttachStatusSelectors(pageRows, &page);
        ok &= Check(pageRows.size() == 1 && pageRows[0].row == &stock && pageRows[0].namedStatus &&
            pageRows[0].namedStatus != splash, "Direct and splash share stock bytes, never a named binding");
        page.category = "primary"; stock.category = owner.category = "weapons"; stock.slots = "damage.";
        owner.offset = 32; owner.key = "projectile.velocity";
        pageRows = {native}; AttachStatusSelectors(pageRows, &page);
        ok &= Check(pageRows.size() == 1 && pageRows.front().namedStatus,
            "Primary weapon direct damage joins its native selector through the actual projectile damage link");
        stock.category = owner.category = "mod:fixture.copy:weapon";
        pageRows = {native}; AttachStatusSelectors(pageRows, &page);
        ok &= Check(pageRows.size() == 1 && !pageRows.front().namedStatus,
            "A copied weapon does not expose a source-wide override for its stock donor projectile");
        auto copiedRound = Named("fixture.copy", "fixture.copy:round", 425);
        copiedRound.kind = HF_KIND_PROJECTILE;
        SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", 11),
            Named("fixture.beta", "fixture.beta:ward", 12), copiedRound});
        owner.ref = 425;
        Row copiedType = stock;
        copiedType.component = "ProjectileDamage";
        copiedType.ref = 425;
        g_catalog.bySetting["ProjectileDamage\t425\t52"] = &copiedType;
        pageRows = {native}; AttachStatusSelectors(pageRows, &page);
        ok &= Check(pageRows.size() == 1 && pageRows.front().namedStatus &&
            SameStatusSelector(pageRows.front().namedStatus, &stock),
            "A copied weapon joins the copied source through the exact damage link even with a separate projectile type page");
        Row ammo; ammo.object = &page; ammo.pick = "projectile"; ammo.key = owner.fires = "launcher.projectile";
        page.rows.push_back(&ammo);
        const std::string ammoKey = owner.category + "\t" + owner.target + "\t" + ammo.key;
        g_catalog.byEntry[ammoKey] = &ammo;
        badgeLive[&ammo].read = true;
        badgeLive[&ammo].now = 425;
        pageRows = {native}; AttachStatusSelectors(pageRows, &page);
        const auto* exact = pageRows.front().namedStatus;
        badgeLive[&ammo].now = 19;
        ok &= Check(exact && !SameStatusSelector(exact, &stock),
            "An opened direct picker cannot keep editing a copied round after the weapon changes its installed link");
        g_catalog.byEntry.erase(ammoKey);
        badgeLive.erase(&ammo);
        page.rows.pop_back();
        owner.fires.clear();
        g_catalog.bySetting.erase("ProjectileDamage\t425\t52");
        Row different = owner; different.ref = 20; page.rows.push_back(&different);
        pageRows = {native}; AttachStatusSelectors(pageRows, &page);
        ok &= Check(!pageRows.front().namedStatus, "Ambiguous projectile roles stay stock-only");
        stock.category.clear(); stock.slots.clear(); page.rows = {&owner}; page.category = "projectiles";
        ready = false; pageRows = {native}; AttachStatusSelectors(pageRows, &page);
        ok &= Check(pageRows.size() == 1 && !pageRows[0].namedStatus, "Dormant direct route preserves the native picker");
        ready = true; page.category.clear(); page.rows.clear();
    }
    {
        Row explosionOwner;
        explosionOwner.component = "ExplosionSettings";
        explosionOwner.ref = 19;
        auto onPage = [&](const Object& owner, const Row& anchor) {
            Item item; item.row = &anchor;
            std::vector<Item> result{item};
            AttachStatusSelectors(result, &owner);
            return result;
        };
        auto nativeRow = [](const std::vector<Item>& items) -> const Row* {
            for (const auto& item : items)
                if (item.prefix.find("Native lingering area") != std::string::npos && CustomStatusEffectRow(item.row))
                    return item.row;
            return nullptr;
        };
        Object explosion;
        explosion.category = "explosions";
        explosion.rows = {&explosionOwner};
        ok &= Check(!nativeRow(onPage(explosion, explosionOwner)), "A non-ready native field offers no controls");
        nativeArea = true;
        nativeGenerationMissing = true;
        ok &= Check(!nativeRow(onPage(explosion, explosionOwner)), "READY without a native generation offers no controls");
        nativeGenerationMissing = false;
        auto* selected = nativeRow(onPage(explosion, explosionOwner));
        ok &= Check(selected && selected != linkedNativeView, "A ready native field appears separately on its explosion page");
        auto* branch = nativeRow(onPage(page, payload));
        ok &= Check(branch && CustomStatusEffectFor(branch) == CustomStatusEffectFor(selected),
            "The applied payload opens the same named native slot as its standalone explosion");
        withholdDamage = true;
        ok &= Check(nativeRow(onPage(page, payload)) != nullptr, "Native areas do not rely on the blast's DamageInfo status rows");
        withholdDamage = false;
        g_pending[&payload] = {20, false};
        ok &= Check(!nativeRow(onPage(page, payload)), "Pending payload cannot expose a native field selector");
        g_pending.clear();
        appliedPayload = 20;
        ok &= Check(!nativeRow(onPage(page, payload)), "Ready blast is not evidence of a native field on the new source");
        appliedPayload = 19;
        Row otherExplosion = explosionOwner;
        otherExplosion.ref = 20;
        explosion.rows.push_back(&otherExplosion);
        ok &= Check(!nativeRow(onPage(explosion, explosionOwner)), "A page with ambiguous explosion ownership cannot expose the native slot");
        std::vector<Item> collapsed;
        explosion.rows.pop_back();
        AttachStatusSelectors(collapsed, &explosion);
        ok &= Check(!nativeRow(collapsed), "A collapsed explosion has no visible native area controls");
        auto copied = Named("fixture.copy", "fixture.copy:field", 426);
        copied.kind = HF_KIND_EXPLOSION;
        appliedPayload = 426;
        ok &= Check(!nativeRow(onPage(page, payload)), "A copied native area needs a registered stable source");
        SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", 11),
            Named("fixture.beta", "fixture.beta:ward", 12), copied});
        auto* copyRow = nativeRow(onPage(page, payload));
        ok &= Check(copyRow && CustomStatusEffectFor(copyRow) != CustomStatusEffectFor(selected) &&
            StageCustomStatus(copyRow, "fixture.beta:ward") && !PendingOf(&stock) && !PendingOf(linkedNativeView),
            "Selecting a copied native area stages only that source's named slot");
        if (copyRow && PendingOf(CustomStatusEffectFor(copyRow)))
        {
            const auto edit = *PendingOf(CustomStatusEffectFor(copyRow));
            g_pending.clear();
            const auto prior = calls;
            sourceGeneration++;
            ok &= Check(!ApplyCustomStatus(copyRow, edit) && calls == prior,
                "A staged native area edit cannot follow a recreated field source");
        }
        g_pending.clear();
        appliedPayload = 19;
        nativeArea = false;
    }
    {
        auto family = std::make_unique<Object>();
        family->id = "stock/fixture";
        Object* familyPage = family.get();
        g_catalog.objects.push_back(std::move(family));
        Row nativeStock = stock;
        nativeStock.category = "weapons"; nativeStock.target = "fixture";
        nativeStock.slots = "damage.primary."; nativeStock.key = "damage.primary.status_2_type";
        nativeStock.object = familyPage;
        Row beam, arc, spray;
        for (Row* row : {&beam, &arc, &spray})
        { row->category = nativeStock.category; row->target = nativeStock.target; row->object = familyPage; }
        beam.component = "BeamSettings"; beam.ref = 16; beam.key = "beam.primary.radius"; beam.offset = 4;
        arc.component = "ArcSettings"; arc.ref = 16; arc.key = "arc.primary.velocity"; arc.offset = 4;
        spray.component = "WeaponDataComponentData"; spray.ref = STOCK_SPRAY; spray.key = "weapon.ergonomics";
        Item slot; slot.row = &nativeStock;
        auto display = [&](Row& source) {
            familyPage->rows = {&source, &nativeStock};
            Item anchor; anchor.row = &source;
            if (&source == &spray) SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", 11),
                Named("fixture.beta", "fixture.beta:ward", 12)});
            std::vector<Item> items{anchor, slot};
            AttachStatusSelectors(items, familyPage);
            return items;
        };
        ok &= Check(!display(beam)[1].namedStatus, "Beam never offers custom selection without Ready");
        readyBeam = readyArc = readySpray = true;
        const auto beamPage = display(beam), arcPage = display(arc), sprayPage = display(spray);
        ok &= Check(beamPage.size() == 2 && beamPage[1].namedStatus && !beamPage[0].namedStatus,
            "A ready Beam reuses the existing numeric status selector");
        ok &= Check(arcPage.size() == 2 && arcPage[1].namedStatus && arcPage[1].namedStatus != beamPage[1].namedStatus,
            "Arc and Beam can have equal native type and shared damage without aliasing");
        ok &= Check(sprayPage.size() == 2 && sprayPage[1].namedStatus &&
            CustomStatusResetStamp(sprayPage[1].namedStatus).source == STOCK_SPRAY,
            "Spray uses the full weapon resource and reuses the existing numeric picker");
        Item beamAnchor; beamAnchor.row = &beam;
        familyPage->rows = {&beam, &arc, &nativeStock};
        auto ambiguous = std::vector<Item>{beamAnchor, slot};
        readyArc = false;
        AttachStatusSelectors(ambiguous, familyPage);
        ok &= Check(!ambiguous[1].namedStatus, "A shared selector without a unique family association stays numeric");
        readyArc = true;
        beamDamage = 8;
        ok &= Check(!display(beam)[1].namedStatus, "An unrelated live beam damage row cannot decorate the old picker");
        beamDamage = 7;
        sprayProjectile = 19;
        ok &= Check(!display(spray)[1].namedStatus, "A spray using projectile-owned damage cannot masquerade as own spray damage");
        sprayProjectile = 0;
        g_catalog.objects.pop_back();
    }
    const auto projected = ProjectAppliedSplashStatus(&payload, 1);
    ok &= Check(projected && projected->payload == &payload && projected->stock == &stock &&
        projected->stock->shared && projected->source == 19 && projected->slot == 1,
        "Default splash projects the original shared status row and exact native source/slot");
    g_pending[&payload] = {20, false};
    ok &= Check(!ProjectAppliedSplashStatus(&payload, 1), "A pending replacement has not gained a stock selector context");
    g_pending.clear();
    appliedPayload = 20;
    const auto swappedProjection = ProjectAppliedSplashStatus(&payload, 1);
    ok &= Check(swappedProjection && swappedProjection->stock == &stock && swappedProjection->source == 20,
        "Two applied payloads using the same physical row still produce separate named sources");
    withholdPayload = true;
    ok &= Check(!ProjectAppliedSplashStatus(&payload, 1), "No catalogue fallback if live payload read fails");
    withholdPayload = false;
    stock.ref = 8;
    ok &= Check(!ProjectAppliedSplashStatus(&payload, 1), "A mismatched original stock row cannot leak into the projection");
    stock.ref = 7;
    withholdDamage = true;
    ok &= Check(!ProjectAppliedSplashStatus(&payload, 1) && CustomStatusLabel(blast[0].row, "") != "Stock guard",
        "No live splash link means do not present cached DamageInfo as this source's status");
    withholdDamage = false;
    appliedPayload = 19;
    ok &= Check(!ProjectAppliedSplashStatus(&payload, 3), "Native readiness is per exact slot, not a route-wide switch");
    Row expiry = payload;
    expiry.offset = 156;
    nativeArea = true;
    std::vector<Item> twin;
    auto buildBothPayloads = [&]() {
        twin.clear();
        AddCustomStatusRows(twin, &page, 0, "", Delivery::NativeArea, 19, &payload);
        AddCustomStatusRows(twin, &page, 0, "", Delivery::NativeArea, 19, &expiry);
    };
    buildBothPayloads();
    if (!Check(!twin.empty(), "there is a ready Area on the impact payload")) return 1;
    const Row* first = twin.front().row;
    ok &= Check(std::count_if(twin.begin(), twin.end(), [](const Item& item) { return CustomStatusEffectRow(item.row); }) == 1,
        "Two current payload controls for one exact Area do not duplicate the slot on one page");
    g_pending[&payload] = {20, false};
    buildBothPayloads();
    ok &= Check(!twin.empty() && twin.front().row != first && StageCustomStatus(twin.front().row, "fixture.alpha:ward"),
        "With a pending impact swap, the still-applied expiry supplies the visible Area's origin");
    g_pending.clear();
    if (!Check(StageCustomStatus(swapped[0].row, "fixture.beta:ward") && calls == 0 && g_pending.count(CustomStatusEffectFor(swapped[0].row)),
        "Picker action stages the swapped source without writing")) return 1;
    const Pend desired = g_pending.at(CustomStatusEffectFor(swapped[0].row));
    g_pending.clear();
    ok &= Check(!CustomStatusView(swapped[0].row, true).status->size(), "Discard's queue clear restores the effective view");
    ok &= Check(ApplyCustomStatus(swapped[0].row, desired) && writeKind == HF_STATUS_BIND_SPLASH &&
        writeSlot == 1 && writeSource == 20 && selection == "fixture.beta:ward" && saved.size() == 1,
        "Only the selected blast slot writes, not its shared native damage row");
    const Pend reset{0, true, {}, swapped[0].row, CustomStatusResetStamp(swapped[0].row)};
    unsigned oldCalls;
    ok &= Check(ApplyCustomStatus(swapped[0].row, reset) && selection == "(reset)" && saved.empty(),
        "Reset removes only the author override for the selected target");
    g_pending[&payload] = {20, false};
    ok &= Check(!StageCustomStatus(area[0].row, "fixture.alpha:ward") && !g_pending.count(CustomStatusEffectFor(area[0].row)),
        "A staged payload replacement blocks staging an edit projected from the current payload");
    g_pending.clear();
    withholdPayload = true;
    ok &= Check(!ApplyCustomStatus(area[0].row, Pend{0, false, desired.status, area[0].row, {19, sourceGeneration, 12}}) && saved.empty(),
        "Failed live payload readback cannot substitute the catalogue value");
    withholdPayload = false;
    appliedPayload = 20;
    ok &= Check(!ApplyCustomStatus(area[0].row, Pend{0, false, desired.status, area[0].row, {19, sourceGeneration, 12}}) && saved.empty(),
        "A completed payload swap cannot edit the source previously shown on its page");
    appliedPayload = 19;
    if (!Check(StageCustomStatus(area[0].row, "fixture.beta:ward"), "stage the visible weapon's area")) return 1;
    const Pend stagedOnWeapon = g_pending.at(CustomStatusEffectFor(area[0].row));
    g_pending.clear();
    catalog::Object second;
    second.name = "Independent explosion page";
    std::vector<Item> itsOwnArea;
    AddCustomStatusRows(itsOwnArea, &second, 0, "", Delivery::NativeArea, 19);
    if (!Check(itsOwnArea.size() == 1, "another page still has source 19")) return 1;
    appliedPayload = 20;
    oldCalls = calls;
    ok &= Check(!StageCustomStatus(area[0].row, "fixture.alpha:ward") &&
        !ApplyCustomStatus(CustomStatusEffectFor(area[0].row), stagedOnWeapon) && calls == oldCalls,
        "A valid second page cannot vindicate a stale edit from the weapon that stopped using the area");
    g_pending.clear();
    ok &= Check(StageCustomStatus(itsOwnArea[0].row, "fixture.alpha:ward"),
        "the independent actual explosion page can still stage its own edit");
    g_pending.clear();
    appliedPayload = 19;
    removed = true;
    auto unavailable = CustomStatusView(area[0].row, true);
    ok &= Check(unavailable.status && CustomStatusLabel(area[0].row, *unavailable.status) == "Unavailable: fixture.gone:ward" &&
        !StageCustomStatus(area[0].row, "fixture.gone:ward") && StageCustomStatus(area[0].row, "fixture.alpha:ward"),
        "A removed definition remains visible inert; the receipt allows choosing a defined replacement");
    const Pend replacesMissing = g_pending.at(CustomStatusEffectFor(area[0].row));
    g_pending.clear();
    refuseSave = true;
    oldCalls = calls;
    ok &= Check(!ApplyCustomStatus(swapped[0].row, desired) && calls == oldCalls && cancelled == 1 && selection == "(reset)" && saved.empty(),
        "A failed prepare cancels without any native publication or saved rewrite");
    ok &= Check(!ApplyCustomStatus(area[0].row, replacesMissing) && calls == oldCalls && cancelled == 2 && saved.empty() &&
        CustomStatusView(area[0].row, false).status == unavailable.status, "The previous missing layer remains exactly unavailable after disk failure");
    refuseSave = false;
    refuseCommit = true;
    ok &= Check(!ApplyCustomStatus(swapped[0].row, desired) && calls == oldCalls && saved.empty() && !reserved,
        "A stale source or definition cannot publish the staged bytes");
    refuseCommit = false;
    refusePromotion = true;
    ok &= Check(!ApplyCustomStatus(swapped[0].row, desired) && calls == oldCalls + 1 && saved.empty() &&
        g_errors[CustomStatusEffectFor(swapped[0].row)].find("session only") != std::string::npos,
        "Refused final promotion is reported accurately: applied, but the previous durable choice was kept");
    refusePromotion = false;
    ok &= Check(StageCustomStatus(swapped[0].row, "fixture.beta:ward") && g_pending.count(CustomStatusEffectFor(swapped[0].row)),
        "Selecting the same value retries a session-only change instead of silently doing nothing");
    g_pending.clear();
    removed = false;
    const customstatus::Overrides hidden{
        {{Delivery::Hit, uint32_t(19), 1}, {"fixture.alpha:ward", 1, customstatus::SlotChoice::Custom}},
        {{Delivery::Splash, uint32_t(20), 1}, {"fixture.beta:ward", 1, customstatus::SlotChoice::Custom}}
    };
    hfjson::Value settings;
    settings.kind = hfjson::Value::Object;
    if (!Check(customstatus::WriteOverrides(settings, hidden), "seed existing saved hidden bindings")) return 1;
    LoadCustomStatusSettings(settings);
    writeKind = 0;
    oldCalls = calls;
    SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", 11),
        Named("fixture.beta", "fixture.beta:ward", 12)});
    ok &= Check(calls == oldCalls + 2, "Committed Hit and Splash bindings replay only on ready registered sources");
    oldCalls = calls;
    customstatus::Overrides committedArea;
    const customstatus::Target greenArea{Delivery::NativeArea, uint32_t(19), 1};
    const customstatus::Target reservedArea{Delivery::Area, uint32_t(19), 1};
    committedArea.emplace(greenArea, customstatus::Override{"fixture.alpha:ward", 5});
    committedArea.emplace(reservedArea, customstatus::Override{"fixture.beta:ward", 8});
    if (!Check(customstatus::WriteOverrides(settings, committedArea), "seed a previously committed Area binding")) return 1;
    LoadCustomStatusSettings(settings);
    saved = committedArea;
    ready = false;
    auto registry = [&]() {
        SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", 11),
            Named("fixture.beta", "fixture.beta:ward", 12)});
    };
    registry();
    ready = true;
    g_hostStats = true;
    registry();
    ok &= Check(calls == oldCalls, "Unavailable readiness or locked F8 cannot replay even an already-saved Area");
    g_hostStats = false;
    if (!Check(StageCustomStatus(itsOwnArea[0].row, "fixture.beta:ward"), "stage an edit before the earlier stored Area was restored")) return 1;
    const Pend blockedSave = g_pending.at(CustomStatusEffectFor(itsOwnArea[0].row));
    g_pending.clear();
    refuseSave = true;
    ok &= Check(!ApplyCustomStatus(itsOwnArea[0].row, blockedSave) && calls == oldCalls,
        "The attempted edit failed before native applied");
    refuseSave = false;
    const unsigned beforeAreaReplay = calls;
    registry();
    ok &= Check(calls == beforeAreaReplay + 1 && writeKind == HF_STATUS_BIND_NATIVE_AREA && writeSource == 19 &&
        writeSlot == 1 && selection == "fixture.alpha:ward" && saved.size() == 2 && saved.count(reservedArea),
        "An unapplied editor failure must not suppress subsequent restoration of the committed Area");
    registry();
    ok &= Check(calls == beforeAreaReplay + 1, "Content refresh does not replay the same saved choice repeatedly");
    refusePromotion = true;
    ok &= Check(!ApplyCustomStatus(itsOwnArea[0].row, Pend{0, true, {}, itsOwnArea[0].row, CustomStatusResetStamp(itsOwnArea[0].row)}) && selection == "(reset)",
        "A session-only reset is distinct from the committed Area still saved on disk");
    const unsigned afterSessionReset = calls;
    refusePromotion = false;
    registry();
    ok &= Check(calls == afterSessionReset && selection == "(reset)" && saved.count(greenArea),
        "Do not overwrite the session-only reset with the old committed save on a refresh");
    LoadCustomStatusSettings(settings);
    writeKind = 0; /* new game session, no live editor layer */
    g_hostStats = true;
    RestoreCommittedCustomStatuses();
    ok &= Check(calls == afterSessionReset, "A locked settings restore remains inert");
    g_hostStats = false;
    RestoreCommittedCustomStatuses(); /* ReadSession's existing unlock branch, without a content refresh */
    ok &= Check(calls == afterSessionReset + 1 && selection == "fixture.alpha:ward",
        "Unlock can restore a previously skipped Area when the content list did not change");
    ok &= Check(!legacyCalls, "An editor choice must never fall back to author set_status_binding");
    fixtureApi.size = offsetof(HfApi, prepare_status_binding);
    std::vector<Item> legacy;
    AddCustomStatusRows(legacy, &page, 0, "", Delivery::NativeArea, 19);
    ok &= Check(legacy.empty(), "Legacy READY without native receipt must not expose a writable setting");
    fixtureApi.size = sizeof fixtureApi;
    auto modSource = Named("fixture.payload", "fixture.payload:blast", 425);
    modSource.kind = HF_KIND_EXPLOSION;
    auto registerSource = [&]() {
        SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", definition), modSource});
    };
    appliedPayload = 425;
    registerSource();
    std::vector<Item> qualified;
    AddCustomStatusRows(qualified, &page, 0, "", Delivery::NativeArea, 425, &payload);
    if (!Check(!qualified.empty() && StageCustomStatus(qualified.front().row, "fixture.alpha:ward"),
        "Stage a qualified source at its original binding handle")) return 1;
    const Row* original = CustomStatusEffectFor(qualified.front().row);
    const Pend originalEdit = g_pending.at(original);
    g_pending.clear();
    modSource.id = appliedPayload = 426;
    registerSource();
    const unsigned beforeRemap = calls;
    ok &= Check(!ApplyCustomStatus(original, originalEdit) && calls == beforeRemap,
        "A queued user edit cannot follow a re-registered qualified source to a different native handle");
    const auto alias = qualified.front().row;
    auto stageAgain = [&](const char* label) {
        writeKind = 0;
        return Check(StageCustomStatus(alias, "fixture.alpha:ward") && g_pending.count(original), label);
    };
    if (!stageAgain("stage before native source is recreated with its same numeric id")) return 1;
    const Pend beforeRecreate = g_pending.at(original);
    g_pending.clear();
    sourceGeneration++;
    const unsigned beforeEpoch = calls;
    ok &= Check(!ApplyCustomStatus(original, beforeRecreate) && calls == beforeEpoch,
        "A same-handle source generation change cannot inherit the staged edit");
    if (!stageAgain("stage before the selected definition is replaced by another generation")) return 1;
    const Pend beforeDefinition = g_pending.at(original);
    g_pending.clear();
    definition = 21;
    registerSource();
    const unsigned beforeOwner = calls;
    ok &= Check(!ApplyCustomStatus(original, beforeDefinition) && calls == beforeOwner,
        "A replacement definition with the same name cannot inherit the staged effect");
    if (!stageAgain("stage before a source move racing the native prepare boundary")) return 1;
    const Pend beforePrepare = g_pending.at(original);
    g_pending.clear();
    generationMovesDuringPrepare = true;
    const unsigned beforeRace = calls;
    ok &= Check(!ApplyCustomStatus(original, beforePrepare) && calls == beforeRace,
        "The native compare uses the staged generation even after editor-side validation succeeds");
    nativeArea = true;
    appliedPayload = 426;
    Item nativePayload; nativePayload.row = &payload;
    auto readyNative = std::vector<Item>{nativePayload};
    AttachStatusSelectors(readyNative, &page);
    const auto native = std::find_if(readyNative.begin(), readyNative.end(), [](const auto& item) {
        return item.prefix.find("Native lingering area") != std::string::npos && CustomStatusEffectRow(item.row);
    });
    if (!Check(native != readyNative.end(), "Native picker appears at the current copied payload")) return 1;
    const auto* nativeRow = native->row;
    std::vector<PickEntry> nativeOptions;
    FillCustomStatusPicker(nativeRow, "", nativeOptions);
    ok &= Check(!nativeOptions.empty() && nativeOptions.front().label == "No custom effect" &&
        nativeRow->note.find("Does not add targets the field would skip.") != std::string::npos,
        "No custom effect clears only the separate named layer; native targeting remains clear");
    appliedPayload = 19;
    g_pending[&payload] = {426, false};
    std::vector<Item> proposed{nativePayload};
    AttachStatusSelectors(proposed, &page, true);
    const customstatus::Target nativeTarget{Delivery::NativeArea, std::string("fixture.payload:blast"), 1};
    const auto* proposedRow = StatusPresetRow(&page, nativeTarget, proposed, true);
    const customstatus::Override nativeChoice{"fixture.alpha:ward", 2};
    ok &= Check(proposedRow && !StatusPresetRow(&page, nativeTarget, proposed) &&
        StagePresetStatus(proposedRow, nativeChoice) && StatusPresetMatches(proposedRow, nativeChoice, true),
        "Item preset preflight finds the exact staged copied field; an ordinary picker still requires an applied link");
    const auto rejected = g_pending.find(CustomStatusEffectFor(nativeRow));
    if (rejected != g_pending.end())
    {
        const auto staged = rejected->second;
        g_pending.clear();
        const auto writes = calls;
        ok &= Check(!ApplyCustomStatus(nativeRow, staged) && calls == writes,
            "An unapplied preset payload cannot write to the old native field");
        g_errors.erase(CustomStatusEffectFor(nativeRow));
        appliedPayload = 426;
        g_pending[CustomStatusEffectFor(nativeRow)] = staged;
    }
    else { appliedPayload = 426; g_pending.clear(); }
    if (const auto* edit = PendingOf(CustomStatusEffectFor(nativeRow)))
    {
        const auto staged = *edit;
        g_pending.clear();
        ok &= Check(ApplyCustomStatus(nativeRow, staged) && writeKind == HF_STATUS_BIND_NATIVE_AREA &&
            writeSlot == 1 && writeSource == 426 && saved.count(greenArea) && saved.count(reservedArea) &&
            saved.count({Delivery::NativeArea, std::string("fixture.payload:blast"), 1}),
            "Native Apply persists the exact copied type and leaves unrelated native and reserved saved choices");
    }
    {
        Object unopened;
        Row freshPayload = payload;
        freshPayload.object = &unopened;
        collapsedPayload = &freshPayload;
        const auto fresh = CustomStatusSavedRows(&unopened);
        ok &= Check(std::any_of(fresh.begin(), fresh.end(), [](const Row* row) {
            return row->note.find("native targeting") != std::string::npos;
        }), "An unopened page can find an applied status without rendering the collapsed group");
        collapsedPayload = nullptr;
    }
    g_pending[&payload] = {19, false};
    ok &= Check(StatusPresetMatches(nativeRow, nativeChoice, false),
        "A drafted payload swap does not invalidate a preset matching the still-applied payload");
    g_pending.clear();
    nativeOptions.clear();
    FillCustomStatusPicker(nativeRow, "", nativeOptions);
    ok &= Check(std::any_of(nativeOptions.begin(), nativeOptions.end(), [](const auto& option) { return option.resetNamed; }),
        "Native picker offers restoring the author's default after an override");
    mixedNativeFixture=true;
    const auto typedNative=customstatus::ReadBinding(g_host.api,g_host.mod,Delivery::NativeArea,426,1);
    if (!Check(typedNative && typedNative->currentSlot && typedNative->currentSlot->choice==customstatus::SlotChoice::Stock &&
        typedNative->currentSlot->stock==11 && typedNative->currentSlot->strength==42,
        "A native field's actual stock and buildup must use typed slots when supported")) return 1;
    ok &= Check(TypedNativeStatusEffect(nativeRow) && CustomStatusView(nativeRow,false).value==11,
        "The normal F8 face shows the installed stock field status");
    const Row* typedStrength=nullptr;
    std::vector<Item> typedPage{nativePayload};
    AttachStatusSelectors(typedPage,&page);
    for (const auto& line:typedPage)
        if (line.row!=nativeRow && IsCustomStatusRow(line.row) && !CustomStatusEffectRow(line.row) &&
            CustomStatusEffectFor(line.row)==CustomStatusEffectFor(nativeRow)) typedStrength=line.row;
    ok &= Check(typedStrength && CustomStatusView(typedStrength,false).value==42 &&
        WholeNativeStatusStrength(typedStrength) && !StageCustomStatusStrength(typedStrength,12.5) &&
        StageCustomStatusStrength(typedStrength,17) && CustomStatusView(typedStrength,true).value==17,
        "Native stock buildup uses the ordinary strength control with the native whole-number value");
    g_pending.clear();
    const auto nativeStockView=CustomStatusView(nativeRow,false);
    ok &= Check(CustomStatusValueLabel(nativeRow,nativeStockView.base,nativeStockView.defaultStatus)=="Stock guard" &&
        CustomStatusValueLabel(nativeRow,nativeStockView.value,nativeStockView.status)=="Stock guard",
        "Changes shows both stock base and selected stock field labels");
    const customstatus::Override nativeEmpty{{},0,customstatus::SlotChoice::Empty};
    ok &= Check(StagePresetStatus(nativeRow,nativeEmpty) && StatusPresetMatches(nativeRow,nativeEmpty,true),
        "Native field presets stage an exact Empty, without assuming an inherited blank");
    const auto nativeEmptyView=CustomStatusView(nativeRow,true);
    ok &= Check(CustomStatusValueLabel(nativeRow,nativeEmptyView.base,nativeEmptyView.defaultStatus)=="Stock guard" &&
        CustomStatusValueLabel(nativeRow,nativeEmptyView.value,nativeEmptyView.status)=="Empty",
        "Changes distinguishes a typed Empty from its stock field base");
    g_pending.clear();
    const customstatus::Overrides outChoice{{nativeTarget,{{},17,customstatus::SlotChoice::Stock,11}}};
    hfjson::Value savedField;
    savedField.kind=hfjson::Value::Object;
    ok &= Check(customstatus::WriteOverrides(savedField,outChoice) &&
        customstatus::ReadOverrides(savedField).at(nativeTarget).stock==11 &&
        customstatus::ReadOverrides(savedField).at(nativeTarget).strength==17,
        "Native field Stock and buildup round-trip through ordinary settings");
    mixedNativeFixture=false;
    ok &= Check(CustomStatusValueLabel(nativeRow,0,std::nullopt)=="No custom effect",
        "A legacy named-only field retains its clear-label behavior");
    {
        auto copiedBeam = Named("fixture.copy", "fixture.copy:beam", 31);
        copiedBeam.kind = HF_KIND_WEAPON_BEAM;
        SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", definition), copiedBeam, modSource});
        Object copy;
        copy.id = "mod/fixture.copy:weapon";
        Row anchor, copiedStock = stock;
        anchor.object = copiedStock.object = &copy;
        anchor.category = copiedStock.category = "mod:fixture.copy:weapon";
        anchor.target = copiedStock.target = "fixture.copy:weapon";
        anchor.key = "beam.beam.radius"; anchor.component = "BeamSettings"; anchor.offset = 4;
        anchor.ref = 31;
        copiedStock.slots = "damage."; copiedStock.key = "beam.damage.status_2_type";
        Item part; part.row = &anchor;
        auto items = std::vector<Item>{part};
        copy.rows = {&anchor};
        AttachStatusSelectors(items, &copy);
        if (!Check(items.size() == 2 && items[1].row == &stock && items[1].namedStatus,
            "A verified copied beam reuses the donor numeric chooser only where it has no own status row")) return 1;
        const auto* beamChoice = items[1].namedStatus;
        badgeFixture = true;
        badgeAuthors[{BEAM_ROUTE, 31, 1}] = "fixture.alpha:ward";
        StatusAuthorMemo copiedBeamAuthor;
        ok &= Check(HasStatusAuthor(copy, copiedBeamAuthor),
            "An author on an exact projected copied beam slot marks the weapon, even without an own status row");
        badgeAuthors.clear();
        badgeFixture = false;
        ok &= Check(CustomStatusResetStamp(beamChoice).source == 31 &&
            std::string(CombinedStatusPickerNote(beamChoice)).find("Shared by items") != std::string::npos,
            "The copy has its own binding with an explicit type-wide hint");
        copy.rows.push_back(&copiedStock);
        items = {part};
        AttachStatusSelectors(items, &copy);
        ok &= Check(items.size() == 1, "A collapsed own picker is not cloned from the donor");
        Item own; own.row = &copiedStock;
        items = {part, own};
        AttachStatusSelectors(items, &copy);
        ok &= Check(items.size() == 2 && items[1].row == &copiedStock && items[1].namedStatus &&
            CustomStatusEffectFor(items[1].namedStatus) == CustomStatusEffectFor(beamChoice),
            "A visible own picker takes the same exact copied type binding without creating a second chooser");
        ok &= Check(StageCustomStatus(beamChoice, "fixture.alpha:ward") && PendingOf(CustomStatusEffectFor(beamChoice)),
            "The copied Beam can stage a named effect on its own typed binding");
        if (const auto* pending = PendingOf(CustomStatusEffectFor(beamChoice)))
        {
            const auto staged = *pending;
            g_pending.clear();
            ok &= Check(ApplyCustomStatus(beamChoice, staged) && writeKind == BEAM_ROUTE &&
                writeSource == 31 && saved.count({Delivery::Beam, std::string("fixture.copy:beam"), 1}),
                "Apply commits the copied Beam's qualified identity and leaves the numeric selector untouched");
        }
    }
    {
        auto copiedWeapon = Named("fixture.copy", "fixture.copy:flamer", 501);
        copiedWeapon.kind = HF_KIND_ITEM;
        copiedWeapon.entity = COPIED_SPRAY;
        SyncCustomStatusContent({Named("fixture.alpha", "fixture.alpha:ward", definition), copiedWeapon});
        Object copy;
        copy.id = "mod/fixture.copy:flamer";
        Row owner, nativeStock = stock;
        owner.object = nativeStock.object = &copy;
        owner.category = nativeStock.category = "mod:fixture.copy:flamer";
        owner.target = nativeStock.target = "fixture.copy:flamer";
        owner.component = "WeaponDataComponentData"; owner.key = "weapon.ergonomics"; owner.ref = COPIED_SPRAY;
        nativeStock.slots = "damage.primary."; nativeStock.key = "damage.primary.status_2_type";
        copy.rows = {&owner, &nativeStock};
        Item surface, slot; surface.row = &owner; slot.row = &nativeStock;
        std::vector<Item> items{surface, slot};
        AttachStatusSelectors(items, &copy);
        if (!Check(items.size() == 2 && items[1].namedStatus &&
            CustomStatusResetStamp(items[1].namedStatus).source == COPIED_SPRAY,
            "A copied Spray's ready kind uses the full registered entity resource, not the item or damage ID")) return 1;
        const auto* chooser = items[1].namedStatus;
        ok &= Check(StageCustomStatus(chooser, "fixture.alpha:ward") && PendingOf(CustomStatusEffectFor(chooser)),
            "An exact copied Spray using native damage can stage its own mod selection");
        if (const auto* pending = PendingOf(CustomStatusEffectFor(chooser)))
        {
            const auto staged = *pending;
            g_pending.clear();
            ok &= Check(ApplyCustomStatus(chooser, staged) && writeKind == SPRAY_ROUTE && writeSlot == 1 &&
                writeSource == COPIED_SPRAY && saved.count({Delivery::Spray, std::string("fixture.copy:flamer"), 1}),
                "Copied Spray writes and persists its qualified identity, retaining the entire native source width");
        }
    }
    ok &= JoinedSlotLayout();
    ok &= StatusReferenceParity();
    ok &= StatusAuthorBadge();
    ok &= CopiedExplosionBrowse();
    return ok ? 0 : 1;
}
