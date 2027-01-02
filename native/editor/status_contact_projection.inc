struct FamilyContact
{
    Delivery kind;
    uint64_t source;
    std::string group;
};

static std::string DamageGroup(const Row* row, const char* family, const char* field)
{
    const auto prefix = std::string(family) + ".";
    auto key = row->key;
    if (key.rfind(prefix + prefix, 0) == 0) key.erase(0, prefix.size());
    if (key == prefix + field) return "damage.";
    if (key == prefix + "primary." + field) return "damage.primary.";
    if (key == prefix + "primary_impact_arc." + field) return "damage.primary_impact_arc.";
    return {};
}

static std::optional<FamilyContact> TypedFamily(const Row* row)
{
    if (!row || !row->ref) return {};
    if (row->component == "BeamSettings" && row->offset == 4)
    {
        auto group = DamageGroup(row, "beam", "radius");
        if (!group.empty()) return FamilyContact{Delivery::Beam, row->ref, std::move(group)};
    }
    if (row->component == "ArcSettings" && row->offset == 4)
    {
        auto group = DamageGroup(row, "arc", "velocity");
        if (!group.empty()) return FamilyContact{Delivery::Arc, row->ref, std::move(group)};
    }
    return {};
}

static std::optional<FamilyContact> FamilyOf(const Row* anchor, const Row* slot)
{
    if (anchor->target != slot->target || anchor->category != slot->category) return {};
    if (auto typed = TypedFamily(anchor))
    {
        if (slot->slots == typed->group || (typed->group == "damage." && slot->key == "status.type")) return typed;
        return {};
    }
    if (SprayWeaponAnchor(anchor) && (slot->slots == "damage." || slot->slots == "damage.primary." || slot->key == "status.type"))
        return FamilyContact{Delivery::Spray, anchor->ref, slot->slots};
    return {};
}

static std::optional<Target> FamilyTarget(const FamilyContact& candidate, int slot, uint64_t damage)
{
    const auto key = StableTarget(candidate.kind, candidate.source, (uint32_t)slot);
    return key && damage && DamageLink(*key) == damage ? key : std::nullopt;
}

static std::optional<Target> UniqueFamilyTarget(const Object* page, const Row* stock, int slot)
{
    std::optional<Target> target;
    for (const Row* anchor : page->rows)
    {
        const auto candidate = FamilyOf(anchor, stock);
        if (!candidate) continue;
        const auto found = FamilyTarget(*candidate, slot, stock->ref);
        if (!found) continue;
        if (target && (*target < *found || *found < *target)) return {};
        target = found;
    }
    return target;
}

static void AttachFamilyStatus(std::vector<Item>& items, size_t i, const Object* page)
{
    const Row* stock = items[i].row;
    const int slot = ContactSlotIndex(stock);
    if (slot < 0 || items[i].provider || items[i].namedStatus) return;
    if (const auto target = UniqueFamilyTarget(page, stock, slot))
    {
        if (!ReadBinding(g_host.api, g_host.mod, target->delivery, Resolve(*target), target->slot)) return;
        auto& pair = ViewRows(*target, page, nullptr);
        items[i].namedStatus = &pair.effect;
    }
}

static bool SamePhysicalStatus(const Row* row, const Row* stock)
{
    return ContactSlotIndex(row) == ContactSlotIndex(stock) && row->ref == stock->ref;
}

static void AttachCopiedFamilySlot(std::vector<Item>& items, const Object* page, const FamilyContact& family,
    uint32_t slot, int depth)
{
    const auto target = StableTarget(family.kind, family.source, slot);
    if (!target || !std::holds_alternative<std::string>(target->source) ||
        !ReadBinding(g_host.api, g_host.mod, family.kind, family.source, slot)) return;
    const auto* stock = StockRow(*target, false);
    if (ContactSlotIndex(stock) != (int)slot) return;
    /* A shared donor slot stays numeric; do not duplicate any picker the page already owns. */
    if (std::any_of(page->rows.begin(), page->rows.end(), [&](const Row* r) { return SamePhysicalStatus(r, stock); }) ||
        std::any_of(items.begin(), items.end(), [&](const Item& i) { return SamePhysicalStatus(i.row, stock); })) return;
    auto& pair = ViewRows(*target, page, nullptr);
    Item selector; selector.row = stock; selector.namedStatus = &pair.effect;
    selector.prefix = RouteName(target->delivery); selector.depth = depth;
    items.push_back(std::move(selector));
}

static bool UnequalFamily(const FamilyContact& first, const FamilyContact& second)
{
    return first.kind != second.kind || first.source != second.source;
}

static bool OtherFamilyOwnsSlot(const Object* page, const FamilyContact& family, const Row* anchor, uint32_t slot)
{
    const auto selected = StableTarget(family.kind, family.source, slot);
    const uint32_t damage = selected ? DamageLink(*selected) : 0;
    if (!damage) return true;
    for (const Row* row : page->rows)
    {
        if (row == anchor || row->category != anchor->category || row->target != anchor->target) continue;
        const auto other = TypedFamily(row);
        if (other && UnequalFamily(family, *other) && FamilyTarget(*other, slot, damage)) return true;
        const FamilyContact spray{Delivery::Spray, row->ref, family.group};
        if (SprayWeaponAnchor(row) && UnequalFamily(family, spray) && FamilyTarget(spray, slot, damage)) return true;
    }
    return false;
}

static void AttachCopiedFamilySlots(std::vector<Item>& items, const Object* page, size_t original)
{
    if (page->id.rfind("mod/", 0) != 0) return;
    for (size_t i = 0; i < original; ++i)
    {
        const Row* row = items[i].row;
        if (!row || items[i].provider) continue;
        auto candidate = TypedFamily(row);
        if (!candidate && SprayWeaponAnchor(row)) candidate = FamilyContact{Delivery::Spray, row->ref, ""};
        if (!candidate) continue;
        const int depth = items[i].depth;
        for (uint32_t slot = 0; slot < 4; ++slot)
            if (!OtherFamilyOwnsSlot(page, *candidate, row, slot)) AttachCopiedFamilySlot(items, page, *candidate, slot, depth);
    }
}
