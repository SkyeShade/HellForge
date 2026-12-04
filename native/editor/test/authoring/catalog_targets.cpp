#include <cassert>
#include <set>
#include "provider_placement.h"

using namespace editorapp::provider;

static const char* categories[] = {
#include "browse-categories.inc"
};

int main()
{
    /* Each emitted Browse category must accept its own selected page even where no entity is available. */
    std::set<std::string> covered;
    for (const char* category : categories)
    {
        const PageTarget page{0, category, "fixture/Shared display name"};
        const Placement group{0, "", category, page.id};
        assert(TargetMatches(group, page));
        assert(!TargetMatches(group, {0, category, "fixture/Other item"}));
        assert(!TargetMatches(group, {0, "other", page.id}));
        covered.insert(category);
    }
    assert(covered.size() == sizeof categories / sizeof *categories);

    const PageTarget stock{8, "primary", "weapons/Calibration"};
    const PageTarget added{0, "primary", "mod/test.author:calibration"};
    const PageTarget projectile{0, "projectiles", "mod/projectile/test.author/test.author:sample"};
    const PageTarget damage{0, "damage", "damage/8"};
    const PageTarget explosion{0, "explosions", "explosions/8"};
    const Placement legacy{8, "handling"};
    const Placement addition{0, "handling", added.category, added.id};
    assert(TargetMatches(legacy, stock) && !TargetMatches(legacy, added));
    assert(TargetMatches(addition, added) && !TargetMatches(addition, stock));
    assert(TargetMatches({0, "", projectile.category, projectile.id}, projectile));
    assert(!TargetMatches(legacy, damage) && !TargetMatches(legacy, explosion));
    assert(!TargetMatches({0, "", damage.category, damage.id}, explosion));
    assert(!TargetMatches({0, "", "damage", "8"}, {0, "explosions", "8"}));
    assert(!TargetMatches({}, {}));
}
