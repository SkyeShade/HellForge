#include "../provider_sdk.h"
#include <cassert>

extern "C" const HfApi* EnumFixtureApi();
extern "C" HfMod* EnumFixtureEditor();
extern "C" uint64_t EnumFixtureWeapon();
extern "C" int EnumFixtureStart();
extern "C" void EnumFixtureTick();
extern "C" void EnumFixtureRetire();
extern "C" uint64_t EnumFixtureApplied();
extern "C" unsigned EnumFixtureFlags();

int main()
{
    using namespace editorapp::provider;
    const char* owner = "test.owner";
    const char* key = "synthetic_mode";
    const uint64_t weapon = EnumFixtureWeapon();
    assert(EnumFixtureStart());
    HfApi legacy = *EnumFixtureApi();
    legacy.size = offsetof(HfApi, provider_enum_choice);
    {
        Sdk old; Panel panel;
        panel.Bind(old.Bind(&legacy, EnumFixtureEditor(), &legacy));
        panel.Watch(weapon); panel.Tick();
        auto* group = panel.FieldGroup(owner, "synthetic_choices");
        assert(group && group->Get(key) && !group->Get(key)->editable);
    }
    Sdk sdk; Panel panel;
    panel.Bind(sdk.Bind(EnumFixtureApi(), EnumFixtureEditor(), EnumFixtureApi()));
    panel.Watch(0x12345678u); panel.Tick();
    assert(panel.Snapshots().empty());
    panel.Watch(weapon); panel.Tick();
    auto* group = panel.FieldGroup(owner, "synthetic_choices");
    assert(group && group->Get(key));
    const auto* field = group->Get(key);
    assert(field->editable); // Red before SDK choice metadata is wired into F8.
    assert(field->definition.type == Type::Enum && field->definition.choices.size() == 2);
    assert(Text(field->definition, field->configured) == "Auto");
    assert(Text(field->definition, Value(uint64_t(0))) == "First choice");
    assert(Text(field->definition, Value(UINT64_MAX)) == "Second choice");
    assert(!group->Stage(key, uint64_t(7)));
    auto first = ChoiceAt(field->definition, 1);
    assert(first && std::get<uint64_t>(*first) == 0);
    assert(group->Stage(key, *first) && panel.Queue(owner, "synthetic_choices"));
    panel.Tick(); EnumFixtureTick(); panel.Tick();
    assert(group->LastOutcome() == Outcome::Applied && EnumFixtureFlags() == HF_PROVIDER_PRESENT && EnumFixtureApplied() == 0);
    assert(std::holds_alternative<uint64_t>(group->Get(key)->configured));
    assert(group->Stage(key, UINT64_MAX) && panel.Queue(owner, "synthetic_choices"));
    panel.Tick(); EnumFixtureTick(); panel.Tick();
    assert(group->LastOutcome() == Outcome::Applied && EnumFixtureApplied() == UINT64_MAX);
    assert(group->Stage(key, Automatic{}) && panel.Queue(owner, "synthetic_choices"));
    panel.Tick(); EnumFixtureTick(); panel.Tick();
    assert(group->LastOutcome() == Outcome::Applied && EnumFixtureFlags() == HF_PROVIDER_AUTO);
    assert(std::holds_alternative<Automatic>(group->Get(key)->configured));
    EnumFixtureRetire(); panel.Tick();
    assert(panel.Snapshots().empty());
}
