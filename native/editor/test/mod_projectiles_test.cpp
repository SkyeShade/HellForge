#include "../catalog.h"
#include "../provider_authoring.h"
#include "hellforge_mod.h"
#include <cstdio>

static HfContent Projectile(uint32_t type, uint32_t base, const char* owner, const char* identity, const char* title)
{
    HfContent p{};
    p.size = sizeof p;
    p.kind = HF_KIND_PROJECTILE;
    p.id = type;
    p.base = base;
    p.mod = owner;
    p.name = identity;
    p.title = title;
    return p;
}

static bool Check(bool condition, const char* message)
{
    if (!condition) std::fprintf(stderr, "%s\n", message);
    return condition;
}

static catalog::Object* AddStock(catalog::Catalog& catalog, const char* category, uint64_t id,
    const char* component, std::initializer_list<std::pair<const char*, uint32_t>> fields)
{
    auto object = std::make_unique<catalog::Object>();
    object->category = category;
    object->id = std::string(category) + "/" + std::to_string(id);
    object->page.push_back({"Stock group", object->id + "|c|general", "", false, false, {}});
    object->page.front().parts.push_back({"Stock part", object->id + "|c|general|part", "", false, {}});
    for (const auto& [key, offset] : fields)
    {
        catalog.rows.emplace_back();
        auto& row = catalog.rows.back();
        row.object = object.get();
        row.label = row.key = key;
        row.category = category;
        row.target = std::to_string(id);
        row.component = component;
        row.ref = id;
        row.type = HF_TYPE_U32;
        row.offset = offset;
        row.shared = true;
        row.link = std::string(component) + "|" + std::to_string(id) + "|" + std::to_string(offset);
        catalog.byLink[row.link].push_back(&row);
        catalog.byEntry[row.category + '\t' + row.target + '\t' + row.key] = &row;
        catalog.bySetting[row.component + '\t' + row.target + '\t' + std::to_string(offset)] = &row;
        object->rows.push_back(&row);
        object->page.front().parts.front().rows.push_back(&row);
    }
    catalog.objects.push_back(std::move(object));
    return catalog.objects.back().get();
}

static bool RestartWithSavedDamage(const catalog::Row& saved)
{
    catalog::Catalog fresh;
    AddStock(fresh, "projectiles", 14, "ProjectileSettings", {{"velocity", 32}, {"damage", 60}});
    AddStock(fresh, "damage", 1, "DamageInfo", {{"standard_damage", 4}, {"ap_direct", 12}, {"status_1_type", 44}});
    auto b = Projectile(351, 14, "mod.beta", "mod.beta:cobalt", "Sky Spark");
    auto a = Projectile(352, 14, "mod.alpha", "mod.alpha:cobalt", "Sky Spark");
    fresh.SyncModProjectiles({b, a});
    auto* replayed = fresh.Entry(saved.category, saved.target, saved.key);
    return Check(replayed && replayed->ref == 352 && replayed->component == "ProjectileDamage" && replayed->offset == 4 &&
        fresh.Siblings(replayed).size() == 1 && fresh.Setting("ProjectileDamage", 351, 4) != replayed,
        "A fresh catalogue resolves persisted damage to the same declaration under a different runtime type");
}

static bool ProjectileFields()
{
    catalog::Catalog c;
    auto* donor = AddStock(c, "projectiles", 14, "ProjectileSettings", {{"velocity", 32}, {"damage", 60}, {"terminal.impact.explosion", 144}});
    auto* damage = AddStock(c, "damage", 1, "DamageInfo", {{"standard_damage", 4}, {"ap_direct", 12}, {"status_1_type", 44}, {"status_1_strength", 48}});
    damage->rows[2]->slot = damage->rows[3]->slot = 1;
    damage->rows[2]->pick = "status";
    c.references["projectile"].push_back({14, "Vanilla donor", "", "", "", {}, 0, {}});
    auto a = Projectile(351, 14, "mod.alpha", "mod.alpha:cobalt", "Sky Spark");
    auto b = Projectile(352, 14, "mod.beta", "mod.beta:cobalt", "Sky Spark");
    c.SyncModProjectiles({a, b});
    auto pages = c.Of("projectiles");
    if (!Check(pages.size() == 3 && pages[1]->rows.size() == donor->rows.size() + damage->rows.size() && pages[2]->rows.size() == pages[1]->rows.size(),
        "Each copied projectile gets all the donor's stock projectile controls")) return false;

    using namespace editorapp::provider;
    const auto* copied = pages[1];
    const PageTarget page{0, copied->category, copied->id};
    const Snapshot flight{{"test.settings", "flight", 3, 1}, {}, "Flight", {0, "projectile:general", page.category, page.id}};
    const Snapshot impacts{{"test.settings", "impacts", 4, 1}, {}, "Impacts", {0, "damage:general", page.category, page.id}};
    const auto* flightSection = AuthorPage::Section(flight, *copied, page);
    const auto* damageSection = AuthorPage::Section(impacts, *copied, page);
    bool ok = Check(flightSection == &copied->page.at(0) && damageSection == &copied->page.at(1),
        "Exact copied projectile and damage section keys must resolve separately even with the same donor section key");
    ok &= Check(!AuthorPage::Section(flight, *pages[2], {0, pages[2]->category, pages[2]->id}) &&
        !AuthorPage::Section(impacts, *copied, {0, "damage", copied->id}),
        "A copied subsection must not attach to a different copy or a different page type");
    ok &= Check(copied->page.at(0).key == copied->id + "|projectile|" + donor->page.front().key &&
        copied->page.at(1).key == copied->id + "|damage|" + damage->page.front().key,
        "Stable author keys must not replace the existing per-page expansion keys");

    auto* first = pages[1]->rows.front();
    auto* second = pages[2]->rows.front();
    ok &= Check(first->ref == a.id && second->ref == b.id && donor->rows.front()->ref == 14,
        "Each control targets only the item to which it belongs");
    ok &= Check(c.Siblings(first).size() == 1 && c.Siblings(second).size() == 1 && first->target != second->target,
        "A copied row must not alias the donor or the other copy, even with duplicate titles");
    ok &= Check(c.Setting("ProjectileSettings", 351, 32) == first && c.Entry(first->category, first->target, first->key) == first,
        "Direct reads and Local Stats look up the copied row");
    auto* aDamage = c.Setting("ProjectileDamage", 351, 4);
    auto* bDamage = c.Setting("ProjectileDamage", 352, 4);
    const auto* status = c.Setting("ProjectileDamage", 351, 44);
    ok &= Check(aDamage && bDamage && aDamage->link != bDamage->link && !aDamage->shared && !bDamage->shared &&
        c.Setting("DamageInfo", 1, 4) == damage->rows.front(),
        "Damage edits use the copied projectile as owner, never a linked DamageInfo record");
    ok &= Check(c.Setting("CopiedProjectileLink", 351, 60) == pages[1]->rows[1] && !c.Setting("ProjectileSettings", 351, 60) &&
        c.Setting("ProjectileSettings", 14, 60) == donor->rows[1],
        "The damage selection is editable without exposing the hidden private damage record ID");
    ok &= Check(status && status->pick == "status" && status->slot == 1 &&
        c.Entry(status->category, status->target, status->slots + "status_1_strength") == c.Setting("ProjectileDamage", 351, 48),
        "The status picker and its adjacent strength control use the same isolated damage record");
    const auto* source = c.Setting("CopiedProjectileLink", 351, 60);
    const auto* strength = c.Setting("ProjectileDamage", 351, 48);
    if (!source || !status || !strength) return false;
    ok &= Check(catalog::CopiedProjectileOrder(*source, 27) < catalog::CopiedProjectileOrder(*status, 3) &&
        catalog::CopiedProjectileOrder(*status, 3) < catalog::CopiedProjectileOrder(*strength, 2),
        "Apply and saved replays establish the source, then status type, then strength");
    a.id = 357;
    b.id = 351;
    c.SyncModProjectiles({b, a});
    ok &= Check(c.Setting("ProjectileSettings", 357, 32) == first && c.Setting("ProjectileSettings", 351, 32) == second &&
        c.Entry(first->category, first->target, first->key) == first && !c.Setting("ProjectileSettings", 352, 32),
        "Runtime slot reuse rebinds live rows but never their persisted identity");
    ok &= Check(c.Setting("ProjectileDamage", 357, 4) == aDamage && c.Setting("ProjectileDamage", 351, 4) == bDamage,
        "Damage links also follow declaration identity when IDs change");
    c.SyncModProjectiles({});
    ok &= Check(!c.Setting("ProjectileSettings", 351, 32) && !c.Setting("ProjectileSettings", 357, 32) &&
        !c.Entry(first->category, first->target, first->key) && c.Of("projectiles").size() == 1,
        "Unloading removes clients' indexes without removing the donor");
    c.SyncModProjectiles({a});
    ok &= Check(c.Setting("ProjectileSettings", 357, 32) == first && c.Entry(first->category, first->target, first->key) == first,
        "Reload restores the same row and persistence identity");
    return RestartWithSavedDamage(*aDamage) && ok;
}

static bool StableDamageSource()
{
    catalog::Catalog c;
    AddStock(c, "projectiles", 14, "ProjectileSettings", {{"damage", 60}});
    auto own = Projectile(351, 14, "mod.alpha", "mod.alpha:cobalt", "Sky Spark");
    auto donor = Projectile(650, 4, "mod.donor", "mod.donor:corrosive", nullptr);
    donor.kind = HF_KIND_DAMAGE;
    c.SyncModSources({donor});
    c.SyncModProjectiles({own});
    const auto* row = c.Setting("CopiedProjectileLink", 351, 60);
    if (!row) return false;
    std::string key = c.CopiedSourceSaveKey(*row, 650);
    bool ok = Check(!key.empty() && key != row->key && key.find("650") == std::string::npos,
        "The saved key names a declaration, not its runtime ID");
    double value = 0;
    auto other = donor;
    other.mod = "mod.other";
    other.name = "mod.other:corrosive";
    donor.id = 651;
    c.SyncModSources({other, donor});
    ok &= Check(c.SavedEntry(row->category, row->target, key) == row &&
        c.CopiedSourceValue(*row, key, 1, &value) && value == 651,
        "A persisted custom source follows the original declaration after ID reuse");
    c.SyncModSources({other});
    ok &= Check(!c.CopiedSourceValue(*row, key, 1, &value) && c.SavedEntry(row->category, row->target, key) == row,
        "An absent declaration is never retargeted and its edit can still be reset");
    ok &= Check(!c.CopiedSourceValue(*row, row->key, 650, &value) &&
        c.CopiedSourceValue(*row, row->key, 4, &value) && value == 4 &&
        c.CopiedSourceSaveKey(*row, 4) == row->key,
        "Only globally fixed stock IDs are persisted and replayed numerically");
    ok &= Check(c.CopiedSourceSaveKey(*row, 999).empty(), "A bare unknown custom ID is not a persistent identity");
    return ok;
}

static bool StableWeaponPicker()
{
    catalog::Catalog c;
    auto* row = AddStock(c, "weapons", 1, "ProjectileWeaponComponentData", {{"attack.primary.projectile", 0}})->rows[0];
    row->pick = "projectile";
    auto a = Projectile(351, 14, "mod.alpha", "alpha/round", "Sky Spark");
    auto b = Projectile(352, 14, "mod.beta", "beta/round", "Sky Spark");
    c.SyncModSources({a, b});
    const auto key = c.CopiedSourceSaveKey(*row, 351);
    const auto before = c.modSourceKeys;
    std::swap(a.id, b.id);
    c.SyncModSources({a, b});
    double id;
    bool ok = Check(c.CopiedSourceSlotsChanged(*row, before) &&
        c.SavedEntry("mod:projectile-source/weapons", row->target, key) == row &&
        c.CopiedSourceValue(*row, key, 1, &id) && id == 352,
        "The weapon's picker, save and draft must follow the declaration, not the reused number");
    c.SyncModSources({b});
    return Check(!c.CopiedSourceValue(*row, key, 1, &id) && !c.CopiedSourceValue(*row, row->key, 351, &id) &&
        c.CopiedSourceValue(*row, row->key, 14, &id) && id == 14,
        "A missing or legacy custom number cannot resolve to its replacement; stock numbers still work") && ok;
}

static bool StableExplosionSources()
{
    catalog::Catalog c;
    AddStock(c, "projectiles", 14, "ProjectileSettings",
        {{"terminal.impact.explosion", 144}, {"terminal.expiry.explosion", 156}});
    auto own = Projectile(351, 14, "mod.alpha", "mod.alpha:cobalt", "Sky Spark");
    c.SyncModProjectiles({own});
    const auto* impact = c.Setting("ProjectileSettings", 351, 144);
    const auto* expiry = c.Setting("ProjectileSettings", 351, 156);
    if (!impact || !expiry) return false;
    constexpr auto impactKey = "terminal.impact.explosion.source/9:mod.donormod.donor:blast";
    constexpr auto expiryKey = "terminal.expiry.explosion.source/9:mod.donormod.donor:blast";
    double value = -1;
    bool ok = Check(c.SavedEntry(impact->category, impact->target, impactKey) == impact &&
        c.SavedEntry(expiry->category, expiry->target, expiryKey) == expiry,
        "A named impact or expiry save resolves to its own field, even when the declaration is absent");
    ok &= Check(!c.CopiedSourceValue(*impact, impactKey, 1, &value) &&
        !c.CopiedSourceValue(*impact, impact->key, 423, &value) &&
        !c.CopiedSourceValue(*expiry, expiry->key, 423, &value),
        "An absent named or older numeric mod explosion is never replayed");
    ok &= Check(c.CopiedSourceValue(*impact, impact->key, 422, &value) && value == 422 &&
        c.CopiedSourceValue(*expiry, expiry->key, 0, &value) && value == 0,
        "Stock explosion IDs and explicit None keep their numeric meaning");
    auto blast = Projectile(423, 82, "mod.donor", "mod.donor:blast", nullptr);
    auto decoy = Projectile(423, 82, "mod.other", "mod.other:blast", nullptr);
    blast.kind = decoy.kind = HF_KIND_EXPLOSION;
    c.SyncModSources({blast});
    ok &= Check(c.CopiedSourceSaveKey(*impact, 423) == impactKey &&
        c.CopiedSourceSaveKey(*expiry, 423) == expiryKey, "Impact and expiry save stable, independent keys");
    blast.id = 424;
    c.SyncModSources({decoy, blast});
    ok &= Check(c.CopiedSourceValue(*impact, impactKey, 1, &value) && value == 424 &&
        c.CopiedSourceValue(*expiry, expiryKey, 1, &value) && value == 424 &&
        !c.CopiedSourceValue(*expiry, impactKey, 1, &value),
        "Both fields resolve the original explosion after its slot changes, never to the reused ID");
    c.SyncModSources({decoy});
    ok &= Check(!c.CopiedSourceValue(*impact, impactKey, 1, &value) &&
        c.SavedEntry(impact->category, impact->target, impactKey) == impact,
        "Uninstalling the named explosion keeps its save resettable without targeting the replacement");
    return ok;
}

int main()
{
    using catalog::Catalog;
    Catalog c;
    c.references["projectile"].push_back({14, "Vanilla donor", "", "", "", {}, 0, {}});
    auto a = Projectile(351, 14, "mod.alpha", "mod.alpha:cobalt", "Sky Spark");
    auto b = Projectile(352, 14, "mod.beta", "mod.beta:cobalt", "Sky Spark");
    auto legacy = Projectile(353, 14, "mod.alpha", "mod.alpha:blue_shell", "Out of old ABI");
    legacy.size = offsetof(HfContent, title);
    auto damage = Projectile(354, 14, "mod.alpha", "mod.alpha:not_projectile", "Hidden damage");
    damage.kind = HF_KIND_DAMAGE;
    auto duplicate = a;
    duplicate.id = 356;
    auto stock = Projectile(14, 14, "mod.alpha", "mod.alpha:stock", "Not copied");
    c.SyncModProjectiles({a, b, legacy, damage, duplicate, stock});
    auto objects = c.Of("projectiles");
    if (!Check(objects.size() == 3, "Expected only three registered projectile pages")) return 1;

    bool ok = true;
    const auto* aPage = objects[0];
    const auto* bPage = objects[1];
    ok &= Check(aPage->name == "Sky Spark" && bPage->name == "Sky Spark" && aPage->id != bPage->id,
                "Authored labels may duplicate without conflating identities");
    ok &= Check(objects[2]->name == "blue_shell", "An ABI without title falls back to the identity's leaf");
    for (const auto& term : {"sky spark", "vanilla donor", "mod.alpha", "mod.alpha:cobalt"})
        ok &= Check(aPage->search.find(term) != std::string::npos, "Page search must discover author title, owner, base and identity");
    ok &= Check(c.references.at("projectile").size() == 4, "Picker consumes one shared catalogue with no duplicate copy entries");
    const auto* ref = c.Reference("projectile", 351);
    ok &= Check(ref && ref->label == aPage->name && ref->group == "Mods" && ref->note.find("mod.alpha") != std::string::npos, "Picker reference must share page label and include owner");
    ok &= Check(c.Reference("projectile", 14)->label == "Vanilla donor", "Keep stock results unchanged");
    ok &= Check(!c.Reference("projectile", 354) && !c.Reference("projectile", 356) && !c.Reference("projectile", 1e20),
                "Unrelated, duplicate or out-of-range IDs are not results");

    a.title = "Azure Spark";
    a.id = 355;
    b.id = 351;
    c.SyncModProjectiles({a, b});
    objects = c.Of("projectiles");
    ok &= Check(objects.size() == 2 && objects[0] == aPage && objects[1] == bPage, "Refresh preserves active page identity and retires absent content");
    ok &= Check(aPage->name == "Azure Spark" && aPage->search.find("sky spark") == std::string::npos, "Author relabel refreshes search without creating a replacement page");
    ref = c.Reference("projectile", 351);
    ok &= Check(ref && ref->label == "Sky Spark" && ref->note.find("mod.beta") != std::string::npos && !c.Reference("projectile", 352),
                "Picker must follow the new owner of a reused slot");
    c.SyncModProjectiles({});
    ok &= Check(c.Of("projectiles").empty() && !c.Reference("projectile", 351) && !c.Reference("projectile", 355),
                "No stale lookup or visible page after owner is removed");
    ok &= Check(c.references.at("projectile").size() == 1 && c.Reference("projectile", 14)->label == "Vanilla donor",
                "Retiring a mod clears only its ordinary picker entries");
    return StableWeaponPicker() && StableExplosionSources() && StableDamageSource() && ProjectileFields() && ok ? 0 : 1;
}
