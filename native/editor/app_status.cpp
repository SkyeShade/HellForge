#include "app_internal.h"
#include "custom_status_binding.h"
#include <algorithm>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace editorapp
{
namespace
{
using customstatus::Delivery;
using customstatus::Target;
using customstatus::Override;
using customstatus::SlotChoice;

struct StatusRows
{
    Row effect, strength;
};
struct StatusAddress
{
    Target target;
    const Row* type;
    const Row* payload = nullptr;
};

/* A row's key never names shared vanilla damage or a transient registry handle. */
std::map<Target, StatusRows> rows;
std::map<const Row*, StatusAddress> addresses;
std::map<Target, std::map<std::pair<const Object*, const Row*>, StatusRows>> views;
customstatus::Overrides saved;
std::map<Target, customstatus::EditStamp> settledSaved;
std::map<std::pair<Delivery, uint64_t>, std::string> sourceNames;
std::map<std::pair<Delivery, std::string>, uint64_t> sourceIds;
std::map<uint64_t, const Row*> stockSprayAnchors;
std::map<const Object*, unsigned> savedPageProjection;

const StatusAddress* Address(const Row* row)
{
    if (!row || !row->customStatus) return nullptr;
    auto found = addresses.find(row);
    return found == addresses.end() ? nullptr : &found->second;
}

const char* RouteName(Delivery delivery)
{
    switch (delivery)
    {
    case Delivery::Hit: return "Direct hit";
    case Delivery::Splash: return "Blast";
    case Delivery::Area: return "Unavailable area";
    case Delivery::NativeArea: return "Native lingering area";
    case Delivery::Beam: return "Beam contact";
    case Delivery::Arc: return "Arc contact";
    case Delivery::Spray: return "Spray contact";
    }
    return "";
}

Delivery SourceFamily(Delivery delivery)
{
    return delivery == Delivery::Area || delivery == Delivery::NativeArea ? Delivery::Splash : delivery;
}

uint32_t StockTypeLimit(Delivery family)
{
    switch (family)
    {
    case Delivery::Hit: return 351;
    case Delivery::Splash: return 423;
    case Delivery::Beam: return 31;
    case Delivery::Arc: return 17;
    default: return 0;
    }
}

bool SprayWeaponAnchor(const Row* row)
{
    return row->ref && (row->category == "weapons" || row->category == "stratagems" || row->category.rfind("mod:", 0) == 0) &&
        ((row->component == "WeaponDataComponentData" && row->key == "weapon.ergonomics") ||
            (row->component == "WeaponMagazineComponentData" && row->key == "weapon.capacity"));
}

bool StockSource(Delivery delivery, uint64_t source)
{
    if (g_catalog.build != "25480438" || !source) return false;
    return delivery == Delivery::Spray ? stockSprayAnchors.count(source) != 0 : source < StockTypeLimit(SourceFamily(delivery));
}

std::optional<Target> StableTarget(Delivery delivery, uint64_t id, uint32_t slot)
{
    auto found = sourceNames.find({SourceFamily(delivery), id});
    if (found != sourceNames.end())
        return found->second.empty() ? std::nullopt : std::optional<Target>(Target{delivery, found->second, slot});
    if (!StockSource(delivery, id)) return {};
    if (delivery == Delivery::Spray) return Target{delivery, customstatus::SprayResource{id}, slot};
    return Target{delivery, (uint32_t)id, slot};
}

uint64_t Resolve(const Target& target)
{
    if (const auto* id = std::get_if<uint32_t>(&target.source)) return StockSource(target.delivery, *id) ? *id : 0;
    if (const auto* resource = std::get_if<customstatus::SprayResource>(&target.source))
        return target.delivery == Delivery::Spray && StockSource(target.delivery, resource->id) ? resource->id : 0;
    auto found = sourceIds.find({SourceFamily(target.delivery), std::get<std::string>(target.source)});
    return found == sourceIds.end() ? 0 : found->second;
}

std::optional<customstatus::Binding> Read(const StatusAddress& address)
{
    return customstatus::ReadBinding(g_host.api, g_host.mod, address.target.delivery, Resolve(address.target), address.target.slot);
}

uint32_t ReadStatusLink(const char* component, uint64_t source, uint16_t offset)
{
    double value = 0;
    if (!source || !ReadSetting(component, source, offset, HF_TYPE_U32, &value)) return 0;
    return value >= 1 && value <= UINT32_MAX && std::trunc(value) == value ? (uint32_t)value : 0;
}

uint32_t SprayDamageLink(uint64_t source)
{
    double projectile = 0;
    if (!source || !ReadSetting("SprayWeaponComponentData", source, 196, HF_TYPE_U32, &projectile) || projectile != 0) return 0;
    return ReadStatusLink("SprayWeaponComponentData", source, 200);
}

uint32_t DamageLink(const Target& target)
{
    const uint64_t source = Resolve(target);
    switch (target.delivery)
    {
    case Delivery::Hit: return ReadStatusLink("ProjectileSettings", source, 60);
    case Delivery::Splash: return ReadStatusLink("ExplosionSettings", source, 4);
    case Delivery::Beam: return ReadStatusLink("BeamSettings", source, 12);
    case Delivery::Arc: return ReadStatusLink("ArcSettings", source, 36);
    case Delivery::Spray: return SprayDamageLink(source);
    default: return 0;
    }
}

bool StockSplashSlot(const Row* row, uint32_t damage, uint16_t offset, uint32_t slot)
{
    return row && row->component == "DamageInfo" && row->ref == damage && row->offset == offset &&
        row->slot == (int)slot + 1 && row->type == HF_TYPE_U32 && row->applies == "now" && row->pick == "status";
}

const Row* StockRow(const Target& target, bool strength)
{
    if (target.delivery == Delivery::Area || target.delivery == Delivery::NativeArea) return nullptr;
    uint16_t offset = (uint16_t)(44 + 8 * target.slot + (strength ? 4 : 0));
    if (target.delivery == Delivery::Hit)
        if (const Row* row = g_catalog.Setting("ProjectileDamage", Resolve(target), offset)) return row;
    uint32_t damage = DamageLink(target);
    return damage ? g_catalog.Setting("DamageInfo", damage, offset) : nullptr;
}

StatusRows& SourceRows(const Target& target, const Object* page)
{
    auto [found, inserted] = rows.try_emplace(target);
    auto& pair = found->second;
    if (inserted)
    {
        pair.effect.object = pair.strength.object = const_cast<Object*>(page);
        pair.effect.customStatus = pair.strength.customStatus = true;
        std::string stem = std::string("custom_status.") + RouteName(target.delivery) + "." + std::to_string(target.slot + 1);
        pair.effect.key = stem;
        pair.effect.pick = "custom_status";
        pair.effect.type = HF_TYPE_U32;
        pair.effect.label = "Mod status " + std::to_string(target.slot + 1);
        if (target.delivery == Delivery::NativeArea)
        {
            pair.effect.label="Status "+std::to_string(target.slot+1);
            pair.effect.note="Uses this explosion's native targeting. Does not add targets the field would skip.";
        }
        else pair.effect.note = "Chooses one status for this source without editing its shared damage data.";
        pair.effect.applies = pair.strength.applies = "now";
        pair.strength.key = stem + ".strength";
        pair.strength.label = pair.effect.label + " strength";
        pair.strength.type = HF_TYPE_F32;
        pair.strength.hasMin = pair.strength.hasMax = true;
        pair.strength.min = 0.01;
        pair.strength.max = 1000;
        pair.strength.unit = "factor";
        const auto text = std::visit([](const auto& id) -> std::string {
            using Kind = std::decay_t<decltype(id)>;
            if constexpr (std::is_same_v<Kind, uint32_t>) return std::to_string(id);
            else if constexpr (std::is_same_v<Kind, customstatus::SprayResource>) return std::to_string(id.id);
            else return id;
        }, target.source);
        pair.effect.link = stem + "|" + text;
        pair.strength.link = pair.effect.link + "|strength";
        addresses.emplace(&pair.effect, StatusAddress{target, &pair.effect});
        addresses.emplace(&pair.strength, StatusAddress{target, &pair.effect});
    }
    return pair;
}

StatusRows& ViewRows(const Target& target, const Object* page, const Row* payload)
{
    auto& source = SourceRows(target, page);
    auto [found, inserted] = views[target].try_emplace(std::make_pair(page, payload), source);
    auto& pair = found->second;
    if (inserted)
    {
        pair.effect.object = pair.strength.object = const_cast<Object*>(page);
        const StatusAddress address{target, &source.effect, payload};
        addresses.emplace(&pair.effect, address);
        addresses.emplace(&pair.strength, address);
    }
    return pair;
}

static uint64_t StatusPayload(const Row* payload, bool proposed)
{
    if (!payload || !payload->Live()) return 0;
    if (!PendingOf(payload)) return AppliedCustomStatusPayload(payload);
    if (!proposed || payload->component != "ProjectileSettings" ||
        (payload->offset != 144 && payload->offset != 156)) return 0;
    // Only item preset preflight may inspect a valid pending link. Commit still requires native readback.
    const auto choice = ViewOf(payload);
    return choice.has && choice.value >= 1 && choice.value <= UINT32_MAX &&
        std::trunc(choice.value) == choice.value ? (uint64_t)choice.value : 0;
}

static const Row* StatusAmmoRow(const Row& anchor, const Object& page)
{
    if (anchor.fires.empty()) return nullptr;
    const Row* ammo = g_catalog.Entry(anchor.category, anchor.target, anchor.fires);
    return ammo && ammo->object == &page && ammo->pick == "projectile" ? ammo : nullptr;
}

static uint64_t AppliedStatusAmmo(const Row* ammo)
{
    if (!ammo) return 0;
    const LiveState& actual = Live(ammo, true, false);
    return actual.read && actual.now >= 1 && actual.now <= UINT32_MAX && std::trunc(actual.now) == actual.now ?
        (uint64_t)actual.now : 0;
}

bool ContextHasSource(const StatusAddress& address, bool proposed = false)
{
    if (!address.payload) return true;
    const uint64_t source = Resolve(address.target);
    if (address.target.delivery == Delivery::Hit)
        return source && !PendingOf(address.payload) && AppliedStatusAmmo(address.payload) == source;
    return source && StatusPayload(address.payload, proposed) == source;
}

std::string BindingLock(const StatusAddress& address, bool proposed = false)
{
    if (!customstatus::PreparedBindingApi(g_host.api)) return "The custom status is unavailable.";
    return ContextHasSource(address, proposed) ? "" : "Apply the payload change before editing its status.";
}

const Pend* PendingStatus(const StatusAddress& address)
{
    auto found = g_pending.find(address.type);
    return found == g_pending.end() ? nullptr : &found->second;
}

float InitialStrength(const StatusAddress& address, const customstatus::Binding& binding)
{
    if (const Pend* p = PendingStatus(address))
        if (p->status && p->status->strength > 0) return p->status->strength;
    if (binding.currentStrength > 0) return binding.currentStrength;
    if (binding.baseStrength > 0) return binding.baseStrength;
    if (const Row* stock = StockRow(address.target, true))
    {
        const RowView v = ViewOf(stock, false);
        if (v.has && v.value > 0 && v.value <= 1000) return (float)v.value;
    }
    return 1;
}

uint32_t DefinitionId(const std::string& name)
{
    const auto* option = g_catalog.CustomStatus(name);
    return option ? option->definitionId : 0;
}

bool AvailableName(const std::string& name) { return name.empty() || DefinitionId(name); }

RowView NativeSlotValue(const StatusAddress& link, bool strength)
{
    const Row* stock = StockRow(link.target, strength);
    return stock ? ViewOf(stock, false) : RowView{};
}

Override VisibleMixedChoice(const StatusAddress& link, Override choice)
{
    if (choice.choice != SlotChoice::Inherit) return choice;
    const auto type = NativeSlotValue(link, false);
    if (!type.has) return choice;
    const auto stock = (uint32_t)type.value;
    if (!stock) return {{}, 0, SlotChoice::Empty};
    const auto strength = NativeSlotValue(link, true);
    return strength.has ? Override{{}, (float)strength.value, SlotChoice::Stock, stock} : choice;
}

bool SameStatusChoice(const Override& lhs, const Override& rhs)
{
    return lhs.choice == rhs.choice && lhs.stock == rhs.stock && lhs.name == rhs.name && lhs.strength == rhs.strength;
}

bool StageStatus(const Row* origin, const StatusAddress& address, const customstatus::Binding& binding,
    Override value, bool allowInheritedNoOp = true, bool proposed = false)
{
    const uint64_t source = Resolve(address.target);
    if (!source || Locked() || !AvailableName(value.name) || !BindingLock(address, proposed).empty()) return false;
    const bool same = binding.currentSlot ? SameStatusChoice(value, allowInheritedNoOp ?
        VisibleMixedChoice(address, *binding.currentSlot) : *binding.currentSlot) :
        value.name == binding.current &&
        value.strength == binding.currentStrength && (!value.name.empty() || binding.overridden || binding.base.empty());
    if (binding.unavailable.empty() && same && !g_errors.count(address.type))
        g_pending.erase(address.type);
    else
    {
        const customstatus::EditStamp stamp{source, binding.sourceGeneration, DefinitionId(value.name)};
        g_pending[address.type] = {0, false, std::move(value), origin, stamp};
    }
    g_markVersion++;
    return true;
}

}

bool IsCustomStatusRow(const Row* row) { return row && row->customStatus; }
bool CustomStatusEffectRow(const Row* row) { return IsCustomStatusRow(row) && row->pick == "custom_status"; }
const Row* CustomStatusEffectFor(const Row* row)
{
    const auto* link = Address(row);
    return link ? link->type : row;
}

customstatus::EditStamp CustomStatusResetStamp(const Row* row)
{
    const auto* link = Address(row);
    const auto state = link ? Read(*link) : std::nullopt;
    return state ? customstatus::EditStamp{Resolve(link->target), state->sourceGeneration, 0} : customstatus::EditStamp{};
}

void LoadCustomStatusSettings(const hfjson::Value& root)
{
    saved = customstatus::ReadOverrides(root);
    settledSaved.clear();
    savedPageProjection.clear();
}

bool IncludeCustomStatusSettings(hfjson::Value& root)
{
    return customstatus::WriteOverrides(root, saved);
}

static bool CurrentSavedChoice(const Target& target, const Override& value)
{
    return target.delivery==Delivery::NativeArea || !customstatus::MixedSlots(target.delivery) || value.choice!=SlotChoice::Legacy;
}

static bool HasSavedChoice(const Target& target)
{
    const auto found = saved.find(target);
    return found != saved.end() && CurrentSavedChoice(target, found->second);
}

static bool CanReplayStatus(const Target& target, const Override& value, const customstatus::EditStamp& stamp)
{
    const auto prior = settledSaved.find(target);
    if (prior != settledSaved.end() && prior->second.source == stamp.source && prior->second.generation == stamp.generation) return false;
    if (!CurrentSavedChoice(target, value) || (!customstatus::MixedSlots(target.delivery) && !AvailableName(value.name))) return false;
    const auto found = rows.find(target);
    return found == rows.end() || !g_pending.count(&found->second.effect);
}

void RestoreCommittedCustomStatuses()
{
    if (saved.empty() || Locked() || !customstatus::PreparedBindingApi(g_host.api)) return;
    for (const auto& [target, value] : saved)
    {
        const uint64_t source = Resolve(target);
        const auto current = customstatus::ReadBinding(g_host.api, g_host.mod, target.delivery, source, target.slot);
        if (!current) continue;
        const customstatus::EditStamp stamp{source, current->sourceGeneration, DefinitionId(value.name)};
        if (!CanReplayStatus(target, value, stamp)) continue;
        if (current->overridden) { settledSaved[target] = stamp; continue; }
        const auto receipt = customstatus::PrepareBinding(g_host.api, g_host.mod, target.delivery, target.slot, stamp, &value, true);
        /* These bytes were already committed by F8 on an earlier run. No settings file rewrite is needed. */
        if (customstatus::FinishBinding(g_host.api, g_host.mod, receipt, true) == customstatus::FinishResult::Committed)
            settledSaved[target] = stamp;
    }
}

static std::pair<Delivery, uint64_t> RegisteredStatusSource(const HfContent& item)
{
    switch (item.kind)
    {
    case HF_KIND_PROJECTILE: return {Delivery::Hit, item.id};
    case HF_KIND_EXPLOSION: return {Delivery::Splash, item.id};
    case HF_KIND_WEAPON_BEAM: return {Delivery::Beam, item.id};
    case HF_KIND_ARC: return {Delivery::Arc, item.id};
    case HF_KIND_ENTITY: return {Delivery::Spray, item.id};
    case HF_KIND_ITEM:
        return {Delivery::Spray, item.size >= offsetof(HfContent, entity) + sizeof item.entity ? item.entity : 0};
    default: return {Delivery::Hit, 0};
    }
}

static void RememberStatusSource(const HfContent& item)
{
    const auto [family, id] = RegisteredStatusSource(item);
    if (!item.name || !item.mod || !id || (family != Delivery::Spray && (id < StockTypeLimit(family) || id > UINT32_MAX))) return;
    std::string qualified(item.name);
    auto colon = customstatus::QualifiedSeparator(qualified);
    if (colon == std::string::npos || qualified.compare(0, colon, item.mod)) return;
    auto [byId, newId] = sourceNames.emplace(std::make_pair(family, id), qualified);
    auto [byName, newName] = sourceIds.emplace(std::make_pair(family, qualified), id);
    if (family == Delivery::Spray && byId->second == qualified && byName->second == id && !newId && !newName) return;
    if (newId && newName) return;
    /* Neither direction may guess which of two entries owns the value. */
    const auto first = byId->second;
    const auto firstId = byName->second;
    sourceIds[{family, first}] = 0;
    sourceNames[{family, firstId}] = "";
    byId->second.clear();
    byName->second = 0;
}

static void RememberStockSprayAnchors()
{
    stockSprayAnchors.clear();
    for (const auto& page : g_catalog.objects)
        if (page->id.rfind("mod/", 0) != 0)
            for (const Row* row : page->rows)
                if (SprayWeaponAnchor(row)) stockSprayAnchors.emplace(row->ref, row);
}

uint64_t AppliedCustomStatusPayload(const Row* row)
{
    if (!row || !row->Live() || row->pick != "explosion" || row->type != HF_TYPE_U32 || row->offset > UINT16_MAX) return 0;
    return ReadStatusLink(row->component.c_str(), row->ref, (uint16_t)row->offset);
}

static uint64_t ProjectileExplosion(const Row* payload, bool proposed)
{
    if (!payload || payload->component != "ProjectileSettings" ||
        (payload->offset != 144 && payload->offset != 156)) return 0;
    return StatusPayload(payload, proposed);
}

std::optional<SplashStatusProjection> ProjectAppliedSplashStatus(const Row* payload, uint32_t slot, bool proposed)
{
    if (!customstatus::PreparedBindingApi(g_host.api)) return {};
    const uint64_t source = ProjectileExplosion(payload, proposed);
    if (!StableTarget(Delivery::Splash, source, slot) ||
        !customstatus::ReadBinding(g_host.api, g_host.mod, Delivery::Splash, source, slot)) return {};
    const uint32_t damage = ReadStatusLink("ExplosionSettings", source, 4);
    if (!damage) return {};
    const auto offset = (uint16_t)(44 + 8 * slot);
    const Row* stock = g_catalog.Setting("DamageInfo", damage, offset);
    if (!StockSplashSlot(stock, damage, offset, slot)) return {};
    return SplashStatusProjection{payload, stock, source, slot};
}

std::string CustomStatusLock(const Row* row)
{
    const auto* link = Address(row);
    const auto state = link ? Read(*link) : std::nullopt;
    return state ? BindingLock(*link) : "The custom status is unavailable.";
}

static void RefreshStatusPicker()
{
    if (!g_picker.on || (!g_picker.namedStatus && !CustomStatusEffectRow(g_picker.row))) return;
    if ((g_picker.namedStatus && !SameStatusSelector(g_picker.namedStatus, g_picker.row)) ||
        !CustomStatusLock(g_picker.namedStatus ? g_picker.namedStatus : g_picker.row).empty()) { g_picker = {}; return; }
    PickerFill();
    const auto view = PickerCurrentStatusView();
    PickerSelect(view.value, view.status);
}

#include "status_payload_selection.inc"

void SyncCustomStatusContent(const std::vector<HfContent>& all)
{
    std::vector<HfContent> effects;
    sourceIds.clear();
    sourceNames.clear();
    RememberStockSprayAnchors();
    for (const auto& item : all)
    {
        if (item.size < offsetof(HfContent, name) + sizeof item.name) continue;
        if (item.kind == HF_KIND_CUSTOM_STATUS) effects.push_back(item);
        else RememberStatusSource(item);
    }
    if (!customstatus::BindingApi(g_host.api)) return;
    g_catalog.SyncCustomStatusChoices(effects);
    InvalidateStatusAuthorMarks();
    if (!saved.empty() && customstatus::PreparedBindingApi(g_host.api))
    {
        ReadSession();
        RestoreCommittedCustomStatuses();
    }
    g_markVersion++;
    RefreshStatusPicker();
}

std::string CustomStatusLabel(const Row* row, const std::string& name)
{
    if (!name.empty())
    {
        const auto* option = g_catalog.CustomStatus(name);
        return option ? option->label : "Unavailable: " + name;
    }
    if (const auto* link = Address(row))
    {
        if (link->target.delivery == Delivery::NativeArea) return "No custom effect";
        if (const Row* stock = StockRow(link->target, false))
        {
            const RowView view = ViewOf(stock);
            if (view.has && view.value != 0) return RefLabel(stock, view.value);
            if (view.has) return "Empty";
        }
    }
    return "Native status";
}

std::string CustomStatusValueLabel(const Row* row, double number, const std::optional<std::string>& name)
{
    if (name) return CustomStatusLabel(row,*name);
    if (TypedNativeStatusEffect(row)) return RefLabel(row,number);
    const auto* link = Address(row);
    const auto* native = link ? StockRow(link->target, false) : nullptr;
    return native ? RefLabel(native, number) : CustomStatusLabel(row, "");
}

static void DescribeStatus(RowView& v, const StatusAddress& link, const customstatus::Binding& binding,
    std::string& name, float& strength, bool withPending)
{
    auto wanted = saved.find(link.target);
    const bool savedMissing = wanted != saved.end() && !AvailableName(wanted->second.name);
    name = binding.unavailable.empty() ? binding.current : binding.unavailable;
    if (savedMissing && name.empty()) name = wanted->second.name;
    strength = binding.currentStrength;
    v.source = binding.overridden || wanted != saved.end() ? EDITED : name.empty() ? GAME : MODDED;
    if (!withPending || Locked()) return;
    const Pend* edit = PendingStatus(link);
    if (!edit) return;
    v.source = STAGED;
    v.reset = edit->reset;
    if (edit->reset) { name = binding.base; strength = binding.baseStrength; }
    else if (edit->status) { name = edit->status->name; strength = edit->status->strength; }
}

static Override AppliedSlot(const StatusAddress& link, const customstatus::Binding& binding)
{
    const auto wanted = saved.find(link.target);
    if (!binding.overridden && wanted != saved.end() && wanted->second.choice == SlotChoice::Custom &&
        !AvailableName(wanted->second.name))
        return {wanted->second.name, wanted->second.strength, SlotChoice::Custom};
    return *binding.currentSlot;
}

static Override EffectiveSlot(const StatusAddress& link, const customstatus::Binding& binding, bool pending)
{
    if (pending && !Locked())
        if (const Pend* draft = PendingStatus(link))
        {
            if (draft->reset) return *binding.baseSlot;
            if (draft->status) return *draft->status;
        }
    return AppliedSlot(link, binding);
}

static void SlotFace(RowView& view, const StatusAddress& link, const Override& choice, bool effect)
{
    switch (choice.choice)
    {
    case SlotChoice::Custom:
        view.has = effect || AvailableName(choice.name);
        if (effect) view.status = choice.name;
        else view.value = choice.strength;
        break;
    case SlotChoice::Stock:
        view.has = true;
        view.value = effect ? choice.stock : choice.strength;
        break;
    case SlotChoice::Empty:
        view.has = effect;
        break;
    default:
        view = NativeSlotValue(link, !effect);
        if (!effect && NativeSlotValue(link, false).value == 0) view.has = false;
        break;
    }
}

static RowView MixedStatusView(const StatusAddress& link, const customstatus::Binding& binding, bool effect, bool pending)
{
    RowView v, base;
    const bool inherited = binding.baseSlot->choice == SlotChoice::Inherit;
    if (inherited) base = NativeSlotValue(link, !effect);
    else SlotFace(base, link, *binding.baseSlot, effect);
    auto current = EffectiveSlot(link, binding, pending);
    SlotFace(v, link, current, effect);
    /* Keep the ordinary F8 reference, including a readable zero strength on an empty stock slot. */
    v.hasBase = inherited ? base.hasBase : base.has;
    if (link.target.delivery==Delivery::NativeArea && binding.baseSlot->choice==SlotChoice::Empty) v.hasBase=true;
    v.base = inherited ? base.base : base.value;
    v.defaultStatus = std::move(base.status);
    if (binding.overridden || HasSavedChoice(link.target)) v.source = EDITED;
    else if (current.choice == SlotChoice::Custom) v.source = MODDED;
    if (const Pend* draft = pending && !Locked() ? PendingStatus(link) : nullptr)
    {
        v.source = STAGED;
        v.reset = draft->reset;
    }
    return v;
}

RowView CustomStatusView(const Row* row, bool withPending)
{
    RowView v;
    const auto* link = Address(row);
    auto binding = link ? Read(*link) : std::nullopt;
    if (!binding) return v;
    if (binding->currentSlot) return MixedStatusView(*link, *binding, CustomStatusEffectRow(row), withPending);
    std::string name;
    float strength = 0;
    bool effect = CustomStatusEffectRow(row);
    DescribeStatus(v, *link, *binding, name, strength, withPending);
    v.hasBase = effect || !binding->base.empty();
    v.base = binding->baseStrength;
    if (effect) v.defaultStatus = binding->base;
    v.has = effect || (!name.empty() && strength > 0 && AvailableName(name));
    v.value = strength;
    if (effect) v.status = std::move(name);
    return v;
}

bool TypedNativeStatusEffect(const Row* row)
{
    if (!CustomStatusEffectRow(row)) return false;
    const auto* link=Address(row);
    if (!link || link->target.delivery!=Delivery::NativeArea) return false;
    const auto binding=Read(*link);
    return binding && binding->currentSlot.has_value();
}

bool CustomStatusesMayShow()
{
    return customstatus::PreparedBindingApi(g_host.api) && (!g_catalog.customStatuses.empty() || !saved.empty());
}

static bool StatusAlreadyShown(const std::vector<Item>& items, const Row* canonical, const Object* object)
{
    return std::any_of(items.begin(), items.end(), [&](const Item& item) {
        return CustomStatusEffectRow(item.row) && item.row->object == object && CustomStatusEffectFor(item.row) == canonical;
    });
}

static std::optional<customstatus::Binding> ReadProjectedStatus(Delivery delivery,uint64_t source,uint32_t slot,bool named)
{
    auto binding=customstatus::ReadBinding(g_host.api,g_host.mod,delivery,source,slot);
    if (binding && (named || binding->currentSlot)) return binding;
    return {};
}

static bool ProjectStatusRows(Delivery delivery,bool named)
{
    return named || (delivery==Delivery::NativeArea && customstatus::SlotBindingApi(g_host.api));
}

static void AddProjectedStatusRows(std::vector<Item>& items,const Object* object,int depth,const std::string& prefix,
    Delivery delivery,uint64_t source,const Row* payload)
{
    const bool named=CustomStatusesMayShow();
    if (!object || !source || !ProjectStatusRows(delivery,named)) return;
    for (uint32_t slot=0;slot<4;++slot)
    {
        const auto binding=ReadProjectedStatus(delivery,source,slot,named);
        if (!binding) continue;
        auto target = StableTarget(delivery, source, slot);
        if (!target || StatusAlreadyShown(items, &SourceRows(*target, object).effect, object)) continue;
        auto& pair = ViewRows(*target, object, payload);
        Item effect;
        effect.row = &pair.effect; effect.depth = depth;
        effect.prefix = prefix.empty() ? RouteName(delivery) : prefix + SEP + RouteName(delivery);
        items.push_back(effect);
        if (CustomStatusView(&pair.strength, true).has)
        {
            effect.row = &pair.strength;
            items.push_back(effect);
        }
    }
}

void AddCustomStatusRows(std::vector<Item>& items, const Object* object, int depth, const std::string& prefix,
    Delivery delivery, uint64_t source, const Row* payload)
{
    if (!payload || StatusPayload(payload, false) == source)
        AddProjectedStatusRows(items, object, depth, prefix, delivery, source, payload);
}

JoinedStatusView ReadJoinedStatus(const Row* stock, const Row* named)
{
    if (!named) return {ViewOf(stock), {}};
    const auto chosen = ViewOf(named);
    return chosen.status ? JoinedStatusView{{}, chosen} : JoinedStatusView{chosen.has ? chosen : ViewOf(stock), {}};
}

uint64_t StockStatusDurationId(const Row* stock, const Row* named)
{
    const auto choice = ReadJoinedStatus(stock, named);
    return !choice.NamedOnly() && choice.stock.has && choice.stock.value >= 1 &&
        choice.stock.value <= UINT32_MAX ? (uint64_t)choice.stock.value : 0;
}

RowView PickerCurrentStatusView()
{
    if (!g_picker.namedStatus) return ViewOf(g_picker.row);
    auto view = ReadJoinedStatus(g_picker.row, g_picker.namedStatus);
    return view.NamedOnly() ? std::move(view.named) : std::move(view.stock);
}

const Row* CustomStatusRevertRow(const Row* row)
{
    const auto* link = Address(row);
    if (!link || PendingStatus(*link) || HasSavedChoice(link->target) || g_errors.count(link->type)) return row;
    const auto state = Read(*link);
    if (state && state->currentSlot && state->currentSlot->choice == SlotChoice::Inherit)
        if (const Row* stock = StockRow(link->target, !CustomStatusEffectRow(row))) return stock;
    return row;
}

const Row* JoinedStatusRevertRow(const Item& item)
{
    if (!item.namedStatus || !SameStatusSelector(item.namedStatus, item.row)) return item.row;
    return CustomStatusRevertRow(item.namedStatus) == item.namedStatus ? item.namedStatus : item.row;
}

#include "status_selector_projection.inc"
#include "status_slot_presentation.inc"
#include "status_author_marks.inc"

static const Row* SourceHome(const Target& target, uint64_t source)
{
    switch (SourceFamily(target.delivery))
    {
    case Delivery::Hit: return g_catalog.Setting("ProjectileSettings", source, 32);
    case Delivery::Splash: return g_catalog.Setting("ExplosionSettings", source, 16);
    case Delivery::Beam: return g_catalog.Setting("BeamSettings", source, 4);
    case Delivery::Arc: return g_catalog.Setting("ArcSettings", source, 4);
    case Delivery::Spray:
        if (auto found = stockSprayAnchors.find(source); found != stockSprayAnchors.end()) return found->second;
        for (const auto& page : g_catalog.objects)
            for (const Row* row : page->rows)
                if (row->ref == source && SprayWeaponAnchor(row)) return row;
        return nullptr;
    default: return nullptr;
    }
}

static void RememberSavedPages()
{
    if (!customstatus::BindingApi(g_host.api)) return;
    for (const auto& [target, value] : saved)
    {
        if (!CurrentSavedChoice(target, value) || rows.count(target)) continue;
        const auto source = Resolve(target);
        const Row* home = SourceHome(target, source);
        if (home) SourceRows(target, home->object);
    }
}

static const Row* StatusOnPage(const Target& target, const Object* page)
{
    const auto found = views.find(target);
    if (found == views.end()) return nullptr;
    for (const auto& [key, pair] : found->second)
        if (key.first == page && ContextHasSource(*Address(&pair.effect))) return &pair.effect;
    return nullptr;
}

std::vector<const Row*> CustomStatusSavedRows(const Object* object)
{
    if (!customstatus::PreparedBindingApi(g_host.api)) return {};
    if (!object) RememberSavedPages();
    else if (!saved.empty())
    {
        const auto found = savedPageProjection.find(object);
        if (found == savedPageProjection.end() || found->second != g_markVersion)
        {
            /* Reset Item cannot depend on which field groups the player has opened. */
            ItemsForStatusPreset(object);
            savedPageProjection[object] = g_markVersion;
        }
    }
    std::vector<const Row*> list;
    for (const auto& [target, pair] : rows)
    {
        if (!(HasSavedChoice(target) || g_pending.count(&pair.effect) || g_errors.count(&pair.effect))) continue;
        const Row* effect = object ? StatusOnPage(target, object) : &pair.effect;
        if (effect && Read(*Address(effect))) list.push_back(effect);
    }
    return list;
}

bool CustomStatusSaved(const Row* row)
{
    const auto* link = Address(row);
    return link && CustomStatusEffectRow(row) && HasSavedChoice(link->target);
}

bool StageCustomStatus(const Row* row, const std::string& name)
{
    const auto* link = Address(row);
    auto state = link ? Read(*link) : std::nullopt;
    const auto choice = !state || !state->currentSlot ? SlotChoice::Legacy :
        name.empty() ? SlotChoice::Empty : SlotChoice::Custom;
    return state && StageStatus(row, *link, *state, {name, name.empty() ? 0.0f : InitialStrength(*link, *state), choice});
}

bool StageStockStatus(const Row* row, uint32_t stock)
{
    const auto* link = Address(row);
    const auto state = link ? Read(*link) : std::nullopt;
    if (!state || !state->currentSlot) return false;
    if (!stock) return StageStatus(row, *link, *state, {{}, 0, SlotChoice::Empty});
    const auto current = VisibleMixedChoice(*link, EffectiveSlot(*link, *state, true));
    const auto applied = VisibleMixedChoice(*link, *state->currentSlot);
    const auto inherited = VisibleMixedChoice(*link, {{}, 0, SlotChoice::Inherit});
    const float strength = current.stock == stock ? current.strength : applied.stock == stock ? applied.strength :
        inherited.stock == stock ? inherited.strength : InitialStrength(*link, *state);
    if (link->target.delivery==Delivery::NativeArea)
        return stock<128u && StageStatus(row,*link,*state,{{},std::round(strength),SlotChoice::Stock,stock});
    return StageStatus(row, *link, *state, {{}, strength, SlotChoice::Stock, stock});
}

static bool StageMixedStrength(const Row* row, const StatusAddress& link, const customstatus::Binding& state, float value)
{
    auto choice = VisibleMixedChoice(link, EffectiveSlot(link, state, true));
    if ((choice.choice != SlotChoice::Stock && choice.choice != SlotChoice::Custom) || !AvailableName(choice.name)) return false;
    choice.strength = value;
    return StageStatus(row, link, state, std::move(choice));
}

static bool MixedSlotOccupied(const StatusAddress& link, uint32_t slot)
{
    auto target = link.target;
    target.slot = slot;
    const auto* stock = StockRow(target, false);
    auto& pair = ViewRows(target, link.type->object, link.payload);
    const auto view = ViewOf(&pair.effect);
    if (view.has) return view.status ? !view.status->empty() : view.value != 0;
    return stock && ViewOf(stock).value != 0;
}

bool MixedStatusOrder(const Row* named, bool empty)
{
    const auto* link = Address(named);
    if (!link) return false;
    /* The constructor compacts just its stock pairs; the four logical choices stay independently addressable. */
    if (link->target.delivery==Delivery::NativeArea) return true;
    const uint32_t i = link->target.slot;
    if (!empty) return i == 0 || MixedSlotOccupied(*link, i - 1);
    for (uint32_t j = i + 1; j < 4; ++j) if (MixedSlotOccupied(*link, j)) return false;
    return true;
}

static std::optional<Row::Range> NativeStockStrengthRange(const StatusAddress& link)
{
    if (link.target.delivery==Delivery::NativeArea) return Row::Range{true,true,0,1000};
    const auto* native = StockRow(link.target, true);
    if (!native) return {};
    const auto view = ViewOf(native, false);
    return native->RangeWith(view.hasBase, view.base);
}

std::optional<Row::Range> CustomStatusStockStrengthRange(const Row* row)
{
    const auto* link = Address(row);
    const auto state = link && !CustomStatusEffectRow(row) ? Read(*link) : std::nullopt;
    if (state && state->currentSlot &&
        VisibleMixedChoice(*link, EffectiveSlot(*link, *state, true)).choice == SlotChoice::Stock)
        return NativeStockStrengthRange(*link);
    return {};
}

bool WholeNativeStatusStrength(const Row* row)
{
    const auto* link=Address(row);
    return link && link->target.delivery==Delivery::NativeArea && CustomStatusStockStrengthRange(row).has_value();
}

static bool ValidStockStrength(const StatusAddress& link, double value)
{
    if (link.target.delivery==Delivery::NativeArea && (!std::isfinite(value) || std::trunc(value)!=value)) return false;
    const auto range = NativeStockStrengthRange(link);
    return range && std::isfinite(value) && std::abs(value) <= 3.4e38 &&
        (!range->hasMin || value >= range->min) && (!range->hasMax || value <= range->max);
}

static bool StatusStrengthStillCurrent(const StatusAddress& link, const customstatus::Binding& state)
{
    const auto* edit = PendingStatus(link);
    return !edit || (edit->statusStamp.generation == state.sourceGeneration &&
        edit->statusStamp.source == Resolve(link.target) &&
        (!edit->status || edit->statusStamp.definition == DefinitionId(edit->status->name)));
}

bool StageCustomStatusStrength(const Row* row, double value)
{
    const auto* link = Address(row);
    const auto state = link ? Read(*link) : std::nullopt;
    if (!state || !std::isfinite(value) || !StatusStrengthStillCurrent(*link, *state)) return false;
    const bool stock = state->currentSlot &&
        VisibleMixedChoice(*link, EffectiveSlot(*link, *state, true)).choice == SlotChoice::Stock;
    if (stock ? !ValidStockStrength(*link, value) : (value < 0.01 || value > 1000)) return false;
    if (state->currentSlot) return StageMixedStrength(row, *link, *state, (float)value);
    const auto view = CustomStatusView(link->type, true);
    if (!view.status || view.status->empty()) return false;
    return StageStatus(row, *link, *state, {*view.status, (float)value});
}

/* Resolve a fresh projection of the item's current sources, even if the player has collapsed their groups. */
static const Row* PresetStatusSelector(const Item& item, const Object* page, bool proposed = false)
{
    const Row* row = ReadyChooser(item, proposed);
    return row && row->object == page ? row : nullptr;
}

customstatus::Overrides SavedStatusOverrides(const Object* page)
{
    customstatus::Overrides result;
    for (const Item& item : ItemsForStatusPreset(page))
        if (const auto* link = Address(PresetStatusSelector(item, page)))
        {
            const auto found = saved.find(link->target);
            if (found != saved.end() && CurrentSavedChoice(found->first, found->second) &&
                found->second.choice != SlotChoice::Inherit)
                result.emplace(*found);
        }
    return result;
}

const Row* StatusPresetRow(const Object* page, const Target& target)
{
    return StatusPresetRow(page, target, ItemsForStatusPreset(page));
}

const Row* StatusPresetRow(const Object* page, const Target& target, const std::vector<Item>& projected, bool proposed)
{
    for (const Item& item : projected)
    {
        const Row* selector = PresetStatusSelector(item, page, proposed);
        if (const auto* link = Address(selector); link && !(link->target < target) && !(target < link->target))
            return selector;
    }
    return nullptr;
}

static bool EmptyPresetStatus(const Override& value)
{
    return value.choice == SlotChoice::Empty || (value.choice == SlotChoice::Legacy && value.name.empty());
}

int PresetStatusOrder(const Row* row, const Override& choice)
{
    const auto* link = Address(row);
    if (!link || link->target.delivery == Delivery::NativeArea) return 6;
    return catalog::StatusSlotOrder((int)link->target.slot + 1, EmptyPresetStatus(choice));
}

int PendingStatusOrder(const Row* row, const Pend& edit)
{
    if (!edit.reset) return edit.status ? PresetStatusOrder(row, *edit.status) : 6;
    const auto* link = Address(row);
    if (!link || link->target.delivery == Delivery::NativeArea) return 6;
    const auto state = Read(*link);
    if (!state) return 6;
    const auto next = state->baseSlot ? VisibleMixedChoice(*link, *state->baseSlot) : Override{state->base, state->baseStrength};
    return PresetStatusOrder(row, next);
}

bool StagePresetStatus(const Row* row, const Override& choice)
{
    const auto* link = Address(row);
    const auto state = link ? Read(*link) : std::nullopt;
    if (!state || !AvailableName(choice.name) || choice.choice == SlotChoice::Inherit) return false;
    if (state->currentSlot)
    {
        if (choice.choice==SlotChoice::Legacy && link->target.delivery!=Delivery::NativeArea) return false;
        if (!MixedStatusOrder(row,EmptyPresetStatus(choice))) return false;
        if (choice.choice == SlotChoice::Stock &&
            (!g_catalog.Reference("status", choice.stock) || !ValidStockStrength(*link, choice.strength))) return false;
    }
    else if (choice.choice != SlotChoice::Legacy) return false;
    /* The preset also stages raw numeric fields, so matching today's inherited value does not restore a typed choice. */
    return StageStatus(row, *link, *state, choice, false, true);
}

static bool AppliedStatusContext(const StatusAddress& link)
{
    if (!link.payload) return true;
    const auto source = Resolve(link.target);
    return source && (link.target.delivery == Delivery::Hit ? AppliedStatusAmmo(link.payload) :
        AppliedCustomStatusPayload(link.payload)) == source;
}

bool StatusPresetMatches(const Row* row, const Override& choice, bool pending)
{
    const auto* link = Address(row);
    const auto state = link ? Read(*link) : std::nullopt;
    if (!state || (pending ? !BindingLock(*link, true).empty() : !AppliedStatusContext(*link)) ||
        !AvailableName(choice.name) ||
        (!state->unavailable.empty() && choice.name == state->unavailable)) return false;
    if (state->currentSlot)
    {
        const auto effective=EffectiveSlot(*link,*state,pending);
        if (link->target.delivery==Delivery::NativeArea && choice.choice==SlotChoice::Legacy)
            return choice.name.empty() ? effective.name.empty() : effective.name==choice.name && effective.strength==choice.strength;
        return SameStatusChoice(choice,effective);
    }
    std::string name;
    float strength = 0;
    RowView view;
    DescribeStatus(view, *link, *state, name, strength, pending);
    return choice.choice == SlotChoice::Legacy && choice.name == name && choice.strength == strength;
}

static bool StatusSaveFailed(const Row* row, customstatus::SaveResult result)
{
    switch (result)
    {
    case customstatus::SaveResult::SaveFailed: SetError(row, "Saving failed. The previous status is unchanged."); break;
    case customstatus::SaveResult::SessionOnly: SetError(row, "Applied for this session only. Your previous saved status was kept."); break;
    default: SetError(row, "HellForge refused the status change. Your saved status was kept."); break;
    }
    return false;
}

static std::string StagedStatusBlock(const StatusAddress& link, const Pend& edit)
{
    const auto state = Read(link);
    if (!state || edit.statusStamp.source != Resolve(link.target) || edit.statusStamp.generation != state->sourceGeneration)
        return "The payload or its mod changed after this edit was staged.";
    if (!edit.reset && (!edit.status || !AvailableName(edit.status->name) || edit.statusStamp.definition != DefinitionId(edit.status->name)))
        return "The selected status changed after this edit was staged.";
    return BindingLock(link);
}

bool ApplyCustomStatus(const Row* row, const Pend& edit)
{
    const auto* link = Address(edit.statusOrigin ? edit.statusOrigin : row);
    if (!link || CustomStatusEffectFor(row) != link->type) return false;
    const std::string block = StagedStatusBlock(*link, edit);
    if (!block.empty())
    {
        SetError(row, block);
        return false;
    }
    auto next = saved;
    if (edit.reset) next.erase(link->target);
    else next[link->target] = *edit.status;
    const uint64_t receipt = customstatus::PrepareBinding(g_host.api, g_host.mod, link->target.delivery,
        link->target.slot, edit.statusStamp, edit.reset ? nullptr : &*edit.status);
    const auto result = SaveCustomStatusSettings(next, receipt);
    /* A live change wins over replay even if only its settings promotion failed. A refused change does not. */
    if (result == customstatus::SaveResult::Saved || result == customstatus::SaveResult::SessionOnly) settledSaved[link->target] = edit.statusStamp;
    if (result != customstatus::SaveResult::Saved) return StatusSaveFailed(link->type, result);
    saved = std::move(next);
    return true;
}

template<class Match>
static void AppendNamedChoices(Match matches, std::vector<PickEntry>& out)
{
    bool heading = false;
    for (const auto& [name, option] : g_catalog.customStatuses)
    {
        if (!matches(option.label + " " + option.owner + " " + name)) continue;
        if (!heading) { out.push_back({true, 0, "Mods"}); heading = true; }
        out.push_back({false, 0, option.label, "Added by " + option.owner, "", {}, name});
    }
}

void FillCustomStatusPicker(const Row* row, const std::string& filter, std::vector<PickEntry>& out, bool combined)
{
    const auto* link = Address(row);
    if (!link || !CustomStatusLock(row).empty()) return;
    auto matches = [&](const std::string& text) { return filter.empty() || Lower(text).find(filter) != std::string::npos; };
    const bool modOnly = combined || link->target.delivery == Delivery::NativeArea;
    auto native = modOnly ? "No custom effect" : CustomStatusLabel(row, "");
    if (!combined && matches(native + " Native status")) out.push_back({false, 0, native,
        modOnly ? "Clear only this source's mod effect" : "Use the underlying native setting", "", {}, std::string{}});
    const char* reset = combined ? "Restore default" : "Restore mod default";
    if (modOnly && (PendingStatus(*link) || HasSavedChoice(link->target)) && matches(reset))
        out.push_back({false, 0, reset, combined ? "Restore this slot's author or stock default" :
            "Forget the saved mod choice; keep the native settings", "", {}, {}, true});
    AppendNamedChoices(matches, out);
}
}
