/* A valid author status marks its exact page like get_live.mod. Local choices are a separate EDITED indication. */
static bool StatusHasAuthor(const Target& key, StatusAuthorMemo& checked)
{
    auto [found, fresh] = checked.try_emplace(key, false);
    if (!fresh) return found->second;
    if (key.delivery!=Delivery::NativeArea && customstatus::MixedSlots(key.delivery) && !ProvenStockStatus(key)) return false;
    const auto binding = customstatus::ReadBinding(g_host.api, g_host.mod, key.delivery, Resolve(key), key.slot);
    found->second = binding && !binding->base.empty() && AvailableName(binding->base);
    return found->second;
}

static bool SourceHasStatusAuthor(Delivery delivery, uint64_t source, StatusAuthorMemo& checked)
{
    for (uint32_t slot = 0; slot < 4; ++slot)
        if (const auto key = StableTarget(delivery, source, slot); key && StatusHasAuthor(*key, checked))
            return true;
    return false;
}

static bool PayloadHasStatusAuthor(uint64_t explosion, bool projectile, StatusAuthorMemo& checked)
{
    return explosion && (SourceHasStatusAuthor(Delivery::NativeArea, explosion, checked) ||
        (projectile && SourceHasStatusAuthor(Delivery::Splash, explosion, checked)));
}

/* Read installed ammo, not the picker or pending respawn/boot entry. An unreadable switch has no exact owner. */
static uint64_t AuthoredRoundOf(const Row& anchor, const Object& page)
{
    return AppliedStatusAmmo(StatusAmmoRow(anchor, page));
}

static bool AuthoredPrimaryRound(const Row& row, const Object& page, StatusAuthorMemo& checked)
{
    const auto round = AuthoredRoundOf(row, page);
    if (!StableTarget(Delivery::Hit, round, 0)) return false;
    if (SourceHasStatusAuthor(Delivery::Hit, round, checked)) return true;
    for (uint16_t offset : {144, 156})
        if (PayloadHasStatusAuthor(ReadStatusLink("ProjectileSettings", round, offset), true, checked)) return true;
    return false;
}

static bool AuthorRouteCurrent(const Row& row, const Object& page)
{
    if (row.fires.empty()) return true;
    const auto round = AuthoredRoundOf(row, page);
    if (!round) return false;
    if (row.component == "ProjectileSettings") return round == row.ref;
    bool found = false;
    for (const Row* anchor : page.rows)
    {
        if (anchor->object != &page || anchor->category != row.category || anchor->target != row.target ||
            anchor->fires != row.fires || !PrimaryProjectileSettings(anchor)) continue;
        if (round != anchor->ref) return false;
        found = true;
    }
    return found;
}

static bool AuthoredInlinePayload(const Row& row, const Object& page, StatusAuthorMemo& checked)
{
    const bool projectile = row.component == "ProjectileSettings" && (row.offset == 144 || row.offset == 156);
    return AuthorRouteCurrent(row, page) && PayloadHasStatusAuthor(AppliedCustomStatusPayload(&row), projectile, checked);
}

bool HasStatusAuthor(const Object& page, StatusAuthorMemo& checked)
{
    if (!page.visible || g_catalog.customStatuses.empty() || !customstatus::PreparedBindingApi(g_host.api)) return false;
    if (page.category == "projectiles")
    {
        const auto source = TypePageSource(&page, "ProjectileSettings");
        if (SourceHasStatusAuthor(Delivery::Hit, source, checked)) return true;
    }
    if (page.category == "explosions" && PayloadHasStatusAuthor(TypePageSource(&page, "ExplosionSettings"), true, checked)) return true;
    std::vector<Item> contactAnchors;
    for (const Row* row : page.rows)
    {
        if (row->object != &page) continue;
        if (page.id.rfind("mod/", 0) == 0 && (TypedFamily(row) || SprayWeaponAnchor(row)) && AuthorRouteCurrent(*row, page))
        {
            Item anchor; anchor.row = row;
            contactAnchors.push_back(anchor);
        }
        if (PrimaryProjectileSettings(row) && AuthoredPrimaryRound(*row, page, checked)) return true;
        if (row->pick == "explosion" && AuthoredInlinePayload(*row, page, checked)) return true;
        if (const int slot = ContactSlotIndex(row); slot >= 0 && AuthorRouteCurrent(*row, page))
            if (const auto key = UniqueFamilyTarget(&page, row, slot); key && StatusHasAuthor(*key, checked)) return true;
    }
    const auto original = contactAnchors.size();
    AttachCopiedFamilySlots(contactAnchors, &page, original);
    for (size_t i = original; i < contactAnchors.size(); ++i)
        if (const auto* link = Address(contactAnchors[i].namedStatus); link && StatusHasAuthor(link->target, checked)) return true;
    return false;
}
