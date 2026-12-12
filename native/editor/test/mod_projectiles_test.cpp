#include "../catalog.h"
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
    return ok ? 0 : 1;
}
