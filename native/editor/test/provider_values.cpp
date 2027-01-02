#include "fixture_assertions.h"
#include "../provider_values.h"
#include <limits>
using namespace editorapp::provider;

static Snapshot make(uint64_t generation, uint64_t revision)
{
    return {
        {"sample.mod", "combat", generation, revision},
        {
            {{"damage", Type::Unsigned, true}, Automatic{}, uint64_t(60), uint64_t(45), "Game baseline", ""},
            {{"delay", Type::Real, false}, 1.0, 1.0, 1.0, "Mod default", ""},
            {{"meter_visible", Type::Bool, true}, Automatic{}, true, true, "Mod default", ""}
        }
    };
}

static void BoundedOverrides()
{
    auto snapshot = make(1, 1);
    auto& field = snapshot.fields[0];
    constexpr uint64_t exact = 9007199254740993ULL;
    field.definition.min = uint64_t(0);
    field.definition.max = exact;
    field.effective = exact + 20;
    Group group;
    assert(group.Observe(snapshot));
    assert(Text(group.Get("damage")->effective) == "9007199254741013");
    assert(group.Stage("damage", exact));
    assert(!group.Stage("damage", exact + 1));
    assert(std::get<uint64_t>(group.Drafts().at("damage")) == exact);
    assert(group.Stage("damage", uint64_t(0)));
    const auto request = group.Submit();
    assert(request && std::get<uint64_t>(request->edits.at("damage")) == 0);
    const Definition signedLimits{"signed", Type::Signed, false, "", "", Value(INT64_MIN), Value(INT64_C(-1))};
    assert(AcceptsEdit(signedLimits, INT64_MIN));
    assert(!AcceptsEdit(signedLimits, int64_t(0)));
    const Definition realLimits{"real", Type::Real, false, "", "", Value(-0.25), Value(0.5)};
    assert(AcceptsEdit(realLimits, 0.5));
    assert(!AcceptsEdit(realLimits, 0.50001));
}

static void UnreportedChoice()
{
    const Definition def{"mode", Type::Enum, true, "", "", {}, {}, {{0, "First"}, {7, "Second"}}};
    assert(ChoiceIndex(def, uint64_t(7)) == 2);
    assert(ChoiceIndex(def, Unavailable{}) == -1);
}

static void FieldValues()
{
    auto snapshot = make(1, 1);
    auto& number = snapshot.fields[0];
    number.effective = uint64_t(1500);
    assert(Text(ControlValue(number)) == "1500");
    number.configured = uint64_t(24);
    assert(Text(ControlValue(number)) == "1500");
    Value zero = uint64_t(0), reset = Automatic{};
    assert(Text(ControlValue(number, &zero)) == "0");
    assert(Text(ControlValue(number, &reset)) == "45");
    number.base = Unavailable{};
    assert(Text(ControlValue(number, &reset)) == "Unavailable");
    number.effective = Unavailable{};
    assert(Text(ControlValue(number)) == "24");
    number.configured = Automatic{};
    assert(Text(ControlValue(number)) == "Unavailable");
    const auto& toggle = snapshot.fields[2];
    assert(std::get<bool>(ControlValue(toggle)));
    assert(!ChoiceAt(toggle.definition, ChoiceIndex(toggle.definition, Unavailable{})));
    assert(std::get<bool>(*ChoiceAt(toggle.definition, 2)));
}

int main()
{
    BoundedOverrides();
    UnreportedChoice();
    FieldValues();
    Group g;
    assert(g.Observe(make(7, 8)));
    assert(Text(g.Get("damage")->configured) == "Auto");
    assert(Text(g.Get("damage")->effective) == "60");
    assert(Text(g.Get("damage")->base) == "45");
    assert(!g.Stage("damage", int64_t(0)));
    assert(g.Stage("meter_visible", false));
    assert(Text(g.Drafts().at("meter_visible")) == "Off");
    assert(g.Discard("meter_visible"));
    assert(g.Stage("damage", uint64_t(0)));
    assert(g.Stage("delay", 2.0));
    auto request = g.Submit();
    assert(request && request->edits.size() == 2 && request->expected.generation == 7 && request->expected.revision == 8);
    assert(!g.Submit());
    assert(!g.Stage("delay", 3.0));
    assert(g.Finish({request->ticket, request->expected, Outcome::Queued, Timing::Reequip, Persistence::NotRequested, {}}));
    assert(g.Drafts().size() == 2 && Text(g.Get("delay")->effective) == "1");
    auto updated = make(7, 9);
    updated.fields[0].configured = updated.fields[0].effective = uint64_t(0);
    updated.fields[1].configured = updated.fields[1].effective = 2.0;
    assert(!g.Finish({request->ticket, request->expected, Outcome::Applied, Timing::Reequip, Persistence::Failed, make(7, 8)}));
    assert(g.Finish({request->ticket, request->expected, Outcome::Applied, Timing::Reequip, Persistence::Failed, updated}));
    assert(Text(g.Get("damage")->effective) == "0" && g.Drafts().empty());
    assert(g.LastOutcome() == Outcome::Applied && g.LastTiming() == Timing::Reequip && g.LastPersistence() == Persistence::Failed);
    assert(g.Stage("damage", Automatic{}));
    request = g.Submit();
    assert(request && g.Finish({request->ticket, request->expected, Outcome::Refused, Timing::Now, Persistence::NotRequested, {}}));
    assert(g.Drafts().size() == 1 && Text(g.Get("damage")->effective) == "0");
    request = g.Submit();
    assert(request);
    assert(g.Observe(make(8, 1)));
    assert(g.Drafts().empty() && g.LastOutcome() == Outcome::Stale);
    assert(!g.Finish({request->ticket, request->expected, Outcome::Applied, Timing::Now, Persistence::Saved, updated}));
    assert(!g.Observe(make(7, 15)));
    assert(Text(g.Get("damage")->effective) == "60");
    assert(!g.Stage("damage", std::numeric_limits<double>::quiet_NaN()));
    assert(!g.Stage("delay", std::numeric_limits<double>::infinity()));
    assert(Text(uint64_t{18446744073709551615ULL}) == "18446744073709551615");
    assert(Text(ContentKey{12, "example.content:bolt"}) == "example.content:bolt");
    assert(Text(0.1) == "0.1");
    assert(std::stod(Text(0.12345678901234567)) == 0.12345678901234567);
    auto absent = make(8, 2);
    absent.fields[0].effective = Unavailable{};
    absent.fields[0].base = Unavailable{};
    absent.fields[0].inactive = "No matching owner";
    absent.fields[0].editable = false;
    assert(g.Observe(std::move(absent)));
    assert(Text(g.Get("damage")->effective) == "Unavailable");
    assert(!g.Stage("damage", uint64_t(8)));
    assert(g.Stage("delay", 3.0));
    request = g.Submit();
    assert(request);
    auto committed = make(8, 3);
    committed.fields[1].configured = committed.fields[1].effective = 3.0;
    assert(g.Finish({request->ticket, request->expected, Outcome::Applied, Timing::NextUse, Persistence::Pending, committed}));
    assert(!g.FinishSave(request->ticket, make(7, 3).id, Persistence::Saved));
    assert(g.FinishSave(request->ticket, committed.id, Persistence::Saved));
    assert(g.LastPersistence() == Persistence::Saved);
    assert(std::string(TimingText(g.LastTiming())) == "Next use");
    assert(StateText(g.LastOutcome(), g.LastPersistence()) == "Applied · Saved");
    assert(!g.Remove(make(7, 99).id));
    assert(g.Remove(make(8, 1).id));
    assert(!g.Observe(make(8, 4)));
    assert(!g.Get("damage"));
    assert(g.Observe(make(9, 1)));
    assert(g.Stage("damage", uint64_t(8)));
    auto canNoLongerEdit = make(9, 1);
    canNoLongerEdit.fields[0].editable = false;
    assert(g.Observe(std::move(canNoLongerEdit)));
    assert(!g.Submit());
    assert(g.Discard("damage"));
    assert(g.Stage("delay", 4.0));
    request = g.Submit();
    assert(request);
    auto illegal = make(9, 2);
    illegal.fields.push_back(illegal.fields[0]);
    assert(!g.Finish({request->ticket, request->expected, Outcome::Applied, Timing::Now, Persistence::NotRequested, illegal}));
    assert(g.Finish({request->ticket, request->expected, Outcome::Refused, Timing::Unknown, Persistence::NotRequested, {}, "Owner no longer allows changes"}));
    assert(g.LastReason() == "Owner no longer allows changes");
    assert(g.Drafts().size() == 1);
}
