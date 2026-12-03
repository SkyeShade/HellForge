/* Same AuthorPage adapter used by the production F8 app, through real provider registry. */
#include <cassert>
#include <iostream>
#include "provider_authoring.h"
#include "provider_sdk.h"

using namespace editorapp::provider;
extern "C" {
const HfApi* FixtureApi(void);
HfMod* FixtureEditor(void);
int FixtureStart(void);
void FixturePump(void);
void FixtureUnloadAuthor(void);
unsigned FixtureBatches(unsigned);
unsigned FixtureValue(unsigned);
unsigned FixtureMask(unsigned);
}

int main()
{
    constexpr uint64_t weapon = 8;
    catalog::Object page;
    page.id = "weapons/Calibration"; page.category = "primary";
    catalog::Row rate, stockOther;
    for (auto* r : {&rate, &stockOther})
    {
        r->object = &page; r->category = "weapons"; r->target = "Calibration"; r->ref = weapon;
        r->component = "WeaponDataComponentData"; r->type = HF_TYPE_U32;
    }
    rate.key = "cadence.standard"; rate.label = "Cadence"; rate.hasMin = rate.hasMax = true; rate.min = 100; rate.max = 1000;
    stockOther.key = "charge.delay"; stockOther.label = "Charge delay";
    page.rows = {&rate, &stockOther};
    catalog::Category section;
    section.key = page.id + "|c|handling";
    section.parts.resize(1); section.parts[0].rows = {&rate, &stockOther};
    page.page.push_back(section);

    assert(FixtureStart());
    const auto* api = FixtureApi();
    Sdk sdk;
    Panel panel;
    panel.Bind(sdk.Bind(api, FixtureEditor(), api));
    panel.Watch(weapon); panel.Tick();
    AuthorPage authoring;
    auto* tuning = panel.FieldGroup("test.owner", "tuning");
    auto* display = panel.FieldGroup("test.foreign", "tuning");
    assert(tuning && display);
    ExistingAddress exact = AddressOf(page, rate);
    AuthorLayout a{tuning->Read()->id, "Calibrate", 20, {
        {"opacity", {}}, {"limit", exact}}};
    AuthorLayout b{display->Read()->id, "Monitor", 10, {
        {"active", {}}, {"opacity", {}}}};
    const auto claim = [&](const ExistingClaim& link) { return link.identity.owner == "test.owner"; };
    bool locked = false;
    auto policy = [&](const catalog::Row&) { ExistingPolicy p; p.explicitOptIn = true; p.hostLocked = locked; return p; };

    // Missing opt-in cannot reorder/change stock or hide an ordinary provider row.
    assert(authoring.Build(panel, page, weapon, {}).empty());
    auto placed = authoring.Build(panel, page, weapon, {a,b}, policy, claim);
    assert(placed.size() == 2 && placed[0].title == "Monitor" && placed[1].title == "Calibrate");
    assert(placed[0].rows.size() == 2 && !placed[0].rows[0].stock);
    assert(placed[1].rows[0].field == "opacity" && placed[1].rows[1].stock == &rate);
    assert(authoring.Moves(placed, &rate) && !authoring.Moves(placed, &stockOther));
    assert(authoring.StageStock(panel, placed[1].rows[1], policy, claim, uint64_t{640}));
    assert(!authoring.StageStock(panel, placed[1].rows[1], policy, claim, uint64_t{1200}));
    assert(tuning->Stage("opacity", .75));
    // Focus is on the custom field, but aliased drafts still honor a late Host lock.
    locked = true;
    assert(!authoring.Queue(panel, a.identity.owner, a.identity.group, a.identity.generation, policy, claim));
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 0);
    // Unrelated mod still uses the ordinary provider queue.
    assert(display->Stage("active", true));
    assert(authoring.Queue(panel, b.identity.owner, b.identity.group, b.identity.generation, policy, claim));
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(1) == 1 && FixtureValue(1) == 1);
    locked = false;
    panel.GuardDispatch([&](const Request& request)
    { return authoring.CanSend(panel, request.expected, request.edits, policy, claim); });
    assert(authoring.Queue(panel, a.identity.owner, a.identity.group, a.identity.generation, policy, claim));
    locked = true;
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 0 && tuning->LastOutcome() == Outcome::Refused);
    locked = false;
    assert(authoring.Queue(panel, a.identity.owner, a.identity.group, a.identity.generation, policy, claim));
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 1 && FixtureValue(0) == 640 && FixtureMask(0) == 3);
    assert(rate.label == "Cadence" && stockOther.label == "Charge delay");
    FixtureUnloadAuthor(); panel.Tick();
    placed = authoring.Build(panel, page, weapon, {a,b}, policy, claim);
    assert(!authoring.Moves(placed, &rate) && !authoring.Moves(placed, &stockOther));

    std::cout << "Native author layout adapter: two real providers, moved-once row, scoped draft/Apply and late Host lock: PASS\n";
}
