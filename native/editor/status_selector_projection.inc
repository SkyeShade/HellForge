/* The catalogue row supplies the stock options; a mixed choice belongs to the installed source and slot. */
static bool SameStockSlot(const Row* a, const Row* b)
{
    return a && b && a->Live() && a->pick == "status" && a->component == b->component &&
        a->ref == b->ref && a->offset == b->offset && a->type == HF_TYPE_U32 && a->slot == b->slot;
}

static bool ContactFamily(Delivery route)
{
    return route == Delivery::Beam || route == Delivery::Arc || route == Delivery::Spray;
}

static int ContactSlotIndex(const Row* row)
{
    if (!row || row->pick != "status" || row->component != "DamageInfo" || row->applies != "now" ||
        row->type != HF_TYPE_U32 || row->offset < 44 || row->offset > 68 || (row->offset - 44) % 8) return -1;
    const int slot = (row->offset - 44) / 8;
    if (!slot && !row->slot && row->key == "status.type") return 0;
    return row->slot == slot + 1 ? slot : -1;
}

bool SameStatusSelector(const Row* named, const Row* stock, bool proposed)
{
    const auto* link = Address(named);
    if (!link || !ContextHasSource(*link, proposed) || !Read(*link)) return false;
    if (ContactFamily(link->target.delivery) || (link->target.delivery == Delivery::Hit && stock && stock->component == "DamageInfo"))
        return ContactSlotIndex(stock) == (int)link->target.slot && stock->ref == DamageLink(link->target);
    return SameStockSlot(stock, StockRow(link->target, false));
}

const char* CombinedStatusPickerNote(const Row* named)
{
    const auto* link = Address(named);
    if (link && (link->target.delivery == Delivery::Beam || link->target.delivery == Delivery::Arc))
        return "One choice per slot. Shared by items using this beam or arc type.";
    if (link && link->target.delivery == Delivery::Spray)
        return "One choice per slot for this spray weapon.";
    return "One choice per slot for this source.";
}

static const Row* ProvenStockStatus(const Target& target)
{
    const Row* stock = StockRow(target, false);
    if (ContactFamily(target.delivery))
        return ContactSlotIndex(stock) == (int)target.slot && stock->ref == DamageLink(target) ? stock : nullptr;
    const uint32_t offset = 44 + 8 * target.slot;
    if (!stock || stock->pick != "status" || stock->applies != "now" || stock->offset != offset ||
        stock->type != HF_TYPE_U32 || stock->slot != (int)target.slot + 1) return nullptr;
    if (stock->component == "ProjectileDamage" && target.delivery == Delivery::Hit && stock->ref == Resolve(target))
        return stock;
    return stock->component == "DamageInfo" && stock->ref == DamageLink(target) ? stock : nullptr;
}

/* The catalogue's terminal.<role>.<phase>.explosion owns only its matching blast group.
 * A physically shared direct-hit slot is not a blast selector. */
static bool SamePayloadGroup(const Row* native, const Row* payload)
{
    if (!native || !payload || native->target != payload->target || native->category != payload->category) return false;
    const auto& key = payload->key;
    if (key.compare(0, 9, "terminal.") || key.size() < 20 || key.compare(key.size() - 10, 10, ".explosion")) return false;
    const auto group = key.substr(9, key.size() - 19);
    if (native->slots == "explosion." + group + ".damage.") return true;
    auto phase = group.rfind('.');
    return phase != std::string::npos && native->slots == "explosion." + group.substr(0, phase) + "_" + group.substr(phase + 1) + ".damage.";
}

static void AttachSlot(std::vector<Item>& items, const Object* page, Delivery route, uint64_t source, uint32_t slot,
    const Row* stock, const Row* payload, int depth, const std::string& prefix)
{
    auto target = StableTarget(route, source, slot);
    if (!target || !stock || !ReadBinding(g_host.api, g_host.mod, route, source, slot)) return;
    auto& pair = ViewRows(*target, page, payload);
    for (const Item& item : items)
        if (item.namedStatus && CustomStatusEffectFor(item.namedStatus) == CustomStatusEffectFor(&pair.effect)) return;
    auto matchesGroup = [&](const Row* row) { return !payload || SamePayloadGroup(row, payload); };
    auto native = std::find_if(items.begin(), items.end(), [&](const Item& item) {
        return !item.namedStatus && !item.provider && SameStockSlot(item.row, stock) && matchesGroup(item.row);
    });
    if (native != items.end()) { native->namedStatus = &pair.effect; return; }
    /* A collapsed native category owns its row. Do not project it a second time below the page. */
    for (const Row* row : page->rows) if (SameStockSlot(row, stock) && matchesGroup(row)) return;
    Item added; added.row = stock; added.namedStatus = &pair.effect;
    added.depth = depth; added.prefix = prefix;
    items.push_back(std::move(added));
}

static uint64_t TypePageSource(const Object* page, const char* component)
{
    uint64_t source = 0;
    for (const Row* r : page->rows)
        if (r->component == component && r->ref)
        {
            if (source && r->ref != source) return 0;
            source = r->ref;
        }
    return source;
}

static void AttachTypeSlots(std::vector<Item>& items,const Object* page,bool named)
{
    const bool hit = page->category == "projectiles";
    if (!hit && page->category != "explosions") return;
    const auto source = TypePageSource(page, hit ? "ProjectileSettings" : "ExplosionSettings");
    if (!source) return;
    const auto delivery = hit ? Delivery::Hit : Delivery::Splash;
    if (named)
        for (uint32_t slot=0;slot<4;++slot)
            if (auto target=StableTarget(delivery,source,slot))
                AttachSlot(items,page,delivery,source,slot,ProvenStockStatus(*target),nullptr,1,RouteName(delivery));
    if (hit) return;
    /* A collapsed explosion section must keep its field controls collapsed too. */
    const auto anchor = std::find_if(items.begin(), items.end(), [&](const Item& item) {
        return item.row && item.row->component == "ExplosionSettings" && item.row->ref == source;
    });
    if (anchor != items.end()) AddCustomStatusRows(items, page, anchor->depth, "", Delivery::NativeArea, source);
}

static bool PrimaryProjectileSettings(const Row* row)
{
    return row->component == "ProjectileSettings" && row->offset == 32 &&
        (row->key == "projectile.velocity" || row->key == "projectile.primary.velocity" || row->key == "projectile.feed_primary.velocity");
}

struct DirectStatusSource { uint64_t type = 0; const Row* ammo = nullptr; };

static DirectStatusSource PrimaryProjectile(const Object* page, const Row* stock)
{
    if (!stock || (stock->category != "weapons" && stock->category.rfind("mod:", 0) != 0) ||
        ContactSlotIndex(stock) < 0 || stock->slot < 1) return {};
    if (stock->slots != "damage." && stock->slots != "damage.primary." && stock->slots != "damage.feed_primary.") return {};
    DirectStatusSource source;
    for (const Row* row : page->rows)
    {
        if (row->target != stock->target || row->category != stock->category || !PrimaryProjectileSettings(row)) continue;
        if (!row->ref || (source.type && source.type != row->ref)) return {};
        const Row& linked = row->fires.empty() ? *stock : *row;
        if (!linked.fires.empty())
        {
            const Row* ammo = StatusAmmoRow(linked, *page);
            if (!ammo || (source.ammo && source.ammo != ammo) || PendingOf(ammo) || AppliedStatusAmmo(ammo) != row->ref) return {};
            source.ammo = ammo;
        }
        source.type = row->ref;
    }
    return source;
}

static void AttachWeaponDirect(std::vector<Item>& items, size_t i, const Object* page)
{
    const Row* stock = items[i].row;
    const auto source = PrimaryProjectile(page, stock);
    if (!source.type || items[i].provider || items[i].namedStatus) return;
    const auto slot = (uint32_t)stock->slot - 1;
    auto target = StableTarget(Delivery::Hit, source.type, slot);
    if (!target || (stock->category != "weapons" && !std::holds_alternative<std::string>(target->source))) return;
    if (DamageLink(*target) != stock->ref || !ProvenStockStatus(*target) ||
        !ReadBinding(g_host.api, g_host.mod, Delivery::Hit, source.type, slot)) return;
    auto& pair = ViewRows(*target, page, source.ammo);
    items[i].namedStatus = &pair.effect;
}

#include "status_contact_projection.inc"

void AttachStatusSelectors(std::vector<Item>& items, const Object* page, bool proposed)
{
    if (!page || !page->visible) return;
    const bool named=CustomStatusesMayShow();
    if (!named && !customstatus::SlotBindingApi(g_host.api)) return;
    const auto original=items.size();
    AttachTypeSlots(items,page,named);
    for (size_t i = 0; i < original; ++i)
    {
        if (named)
        {
            AttachWeaponDirect(items,i,page);
            AttachFamilyStatus(items,i,page);
        }
        const Row* payload = items[i].row;
        if (!payload || payload->pick != "explosion") continue;
        const int depth = items[i].depth;
        if (named)
            for (uint32_t slot=0;slot<4;++slot)
                if (auto p=ProjectAppliedSplashStatus(payload,slot,proposed))
                    AttachSlot(items,page,Delivery::Splash,p->source,slot,p->stock,payload,depth,payload->label+SEP+"Blast");
        if (uint64_t source = ProjectileExplosion(payload, proposed))
            AddProjectedStatusRows(items, page, depth, payload->label, Delivery::NativeArea, source, payload);
    }
    if (named) AttachCopiedFamilySlots(items,page,original);
}
