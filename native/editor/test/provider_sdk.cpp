#include "fixture_assertions.h"
#include "../provider_sdk.h"
#include <cstring>
using namespace editorapp::provider;

#if defined(HF_PROVIDER_MAX_FIELDS)
static uint64_t revision;
static uint32_t status = HF_PROVIDER_QUEUED;
static bool ownerPresent = true, assigned = true;
static uint32_t submitted;
static uint32_t flags;
static uint32_t targetKind = HF_KIND_ENTITY;

static HfProviderValue Unsigned(uint64_t v, uint32_t gv = HF_PROVIDER_U64)
{
    HfProviderValue out{};
    out.type = gv;
    out.flags = HF_PROVIDER_PRESENT;
    out.data.u64 = v;
    return out;
}

static int GroupAt(HfMod*, uint32_t index, HfProviderGroup* out)
{
    if (!ownerPresent || index) return 0;
    *out = {sizeof *out, 2, 7, revision, "example.mod", "group", "Group title", HF_KIND_ENTITY, 0, assigned ? 8u : 15u, "heat", {}, {}
#ifdef HF_PROVIDER_CATEGORY_POSITION_V1
        , 0, 0
#endif
    };
    if (targetKind != HF_KIND_ENTITY)
    {
        out->target_kind = targetKind;
        out->target = 0;
        out->target_section[0] = 0;
    }
    return 1;
}

static int FieldAt(HfMod*, uint64_t gen, uint64_t rev, uint32_t index, HfProviderField* out)
{
    if (gen != 7 || rev != revision || index > 1) return 0;
    *out = {};
    out->size = sizeof *out;
    out->flags = HF_PROVIDER_EDITABLE | HF_PROVIDER_ALLOW_AUTO;
    if (index)
    {
        out->type = HF_PROVIDER_ENUM;
        strcpy(out->key, "enum");
        out->default_value = out->configured = out->effective = Unsigned(1, HF_PROVIDER_ENUM);
    }
    else
    {
        out->type = HF_PROVIDER_U64;
        strcpy(out->key, "number");
        out->default_value = Unsigned(100);
        out->effective = Unsigned(5);
        out->configured = revision ? Unsigned(UINT64_MAX) : HfProviderValue{HF_PROVIDER_U64, HF_PROVIDER_AUTO, {}};
    }
    return 1;
}

static uint64_t Submit(HfMod*, const HfProviderBatch* batch)
{
    assert(batch->size == sizeof *batch && batch->generation == 7 && batch->revision == revision && batch->count == 1);
    assert(std::string(batch->edits[0].key) == "number" && batch->edits[0].value.data.u64 == UINT64_MAX);
    flags = batch->edits[0].value.flags;
    submitted++;
    return 12;
}

static int Poll(HfMod*, uint64_t ticket, HfProviderReceipt* out)
{
    assert(ticket == 12);
    *out = {sizeof *out, status, HF_PROVIDER_EFFECT_NEXT_USE, HF_PROVIDER_PERSIST_FAILED, 12, 7, revision, ""};
    return 1;
}
#endif

int main()
{
    Sdk sdk;
    HfApi api{};
    uint64_t owner = 0;
    auto* mod = reinterpret_cast<HfMod*>(&owner);
    assert(!sdk.Bind(&api, mod, &api));
    api.size = sizeof api;
    assert(!sdk.Bind(&api, mod, &api));
#if defined(HF_PROVIDER_MAX_FIELDS)
    api.provider_group = GroupAt;
    api.provider_field = FieldAt;
    api.provider_submit = Submit;
    api.provider_poll = Poll;
    assert(!sdk.Bind(&api, mod, nullptr));  // An unrelated private SDK can have a similarly sized table.
    Panel panel;
    panel.Bind(sdk.Bind(&api, mod, &api));
    panel.Tick();
    panel.Watch(8);
    panel.Tick();
    auto* group = panel.FieldGroup("example.mod", "group");
    assert(panel.Snapshots().size() == 1);
    assert(group && group->Read()->title == "Group title" && !group->Get("enum")->editable);
    assert(Text(group->Get("number")->configured) == "Auto");
    assert(group->Stage("number", UINT64_MAX) && panel.Queue("example.mod", "group"));
    panel.Tick();
    assert(submitted == 1 && flags == HF_PROVIDER_PRESENT);
    panel.Tick();
    assert(group->LastOutcome() == Outcome::Queued);
    status = HF_PROVIDER_COMMITTED;
    revision = 1;
    panel.Tick();
    assert(group->LastOutcome() == Outcome::Applied && group->LastPersistence() == Persistence::Failed);
    assert(Text(group->Get("number")->configured) == "18446744073709551615");
    assert(Text(group->Get("number")->effective) == "5" && group->LastTiming() == Timing::NextUse);
    assigned = false;
    panel.Tick();
    assert(panel.Available("example.mod") && panel.Snapshots().empty());
    ownerPresent = false;
    panel.Tick();
    assert(!panel.Available("example.mod") && panel.Owner().empty());

    ownerPresent = true;
    targetKind = 0;
    const auto& listed = sdk.BrowseSnapshots("example.mod");
    assert(listed.size() == 1 && listed.at(7).placement.untargeted);
    assert(!TargetMatches(listed.at(7).placement, {0, "projectiles", "mod/projectile/example.mod/example.mod:round"}));
    Panel modSettings;
    modSettings.Bind(sdk.Bind(&api, mod, &api));
    modSettings.Tick();
    assert(modSettings.Open("example.mod"));
    modSettings.Tick();
    auto* noTarget = modSettings.Find("group");
    assert(noTarget && noTarget->Read()->placement.untargeted && modSettings.Snapshots().empty());
    const unsigned before = submitted;
    assert(noTarget->Stage("number", UINT64_MAX) && modSettings.Queue("group"));
    modSettings.Tick();
    assert(submitted == before + 1);
    ownerPresent = false;
    modSettings.Tick();
    assert(!modSettings.FieldGroup("example.mod", "group") && !modSettings.Queue("example.mod", "group", 7));
    ownerPresent = true;
    targetKind = HF_KIND_PROJECTILE; /* an unrecognized explicit target is not untargeted */
    assert(sdk.BrowseSnapshots("example.mod").empty());
#endif
}
