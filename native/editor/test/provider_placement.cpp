#include "fixture_assertions.h"
#include "../provider_placement.h"

int main()
{
    using namespace editorapp::provider;
    const auto page = WeaponPage("primary", "weapons/Synthetic", {
        {"weapons","Wrong donor",2,true}, {"weapons","Synthetic",8,true},
        {"weapons","Synthetic",31,false}, {"other","Synthetic",14,true}});
    assert(page == 8);
    assert(WeaponPage("secondary", "weapons/Synthetic", {{"weapons","Synthetic",8,true}}) == 8);
    assert(!WeaponPage("vehicles", "vehicles/Synthetic", {{"weapons","Synthetic",8,true}}));
    assert(!WeaponPage("primary", "mod/item/mirror", {{"weapons","Synthetic",8,true}}));
    assert(!WeaponPage("primary", "weapons/Synthetic", {{"weapons","Synthetic",8,true},{"weapons","Synthetic",9,true}}));
    assert(WeaponPage("primary", "weapons/Synthetic", {{"weapons","Synthetic",8,true},{"weapons","Synthetic",8,true}}) == 8);
    assert(!WeaponPage("primary", "weapons/Synthetic!", {{"weapons","Synthetic",8,true}}));

    const Placement heat{8, "heat"};
    assert(Attached(heat, page, "weapons/Synthetic", "weapons/Synthetic|c|heat"));
    assert(!Attached(heat, page, "weapons/Synthetic", "weapons/Synthetic|c|heat|Upper"));
    assert(!Attached(heat, page, "weapons/Synthetic", "weapons/Synthetic|c|damage"));
    assert(!Attached(heat, page, "weapons/Synthetic", "weapons/Other|c|heat"));
    assert(!Attached(heat, 2, "weapons/Synthetic", "weapons/Synthetic|c|heat"));
    assert(!Attached(Placement{8,""}, page, "weapons/Synthetic", "weapons/Synthetic|c|heat"));
    assert(!Attached(Placement{8,"heat|Upper"}, page, "weapons/Synthetic", "weapons/Synthetic|c|heat|Upper"));
    assert(!Attached(Placement{0,"heat"}, page, "weapons/Synthetic", "weapons/Synthetic|c|heat"));
}
