/* The editor replays saved values through its real replay path; no game process or game data. */
#include <algorithm>
#include <cassert>
#include <iostream>
#include "catalog.h"
#include "hellforge_mod.h"

using catalog::Row;
static catalog::Catalog g_catalog;
static HfApi api{};
static struct { const HfApi* api; HfMod* mod; } g_host{&api, nullptr};
static HfSession g_session{}, backendSession{};
static bool locked, ready, refuses;
static int g_modRole = -1;
[[maybe_unused]] static unsigned g_markVersion;
static std::set<const Row*> g_modLive;
static std::map<const Row*, double> g_live;
static std::map<const Row*, std::string> errors;
static std::vector<std::pair<const Row*, double>> writes;

[[maybe_unused]] static long InterlockedCompareExchange(volatile long* p, long value, long expected)
{ const long old = *p; if (old == expected) *p = value; return old; }
[[maybe_unused]] static long InterlockedExchange(volatile long* p, long value)
{ const long old = *p; *p = value; return old; }
using LONG = long;

namespace localstats
{
struct Entry { std::string category, target, key; double value; };
static std::vector<Entry> entries;
bool IsMod(const std::string& cat) { return cat.rfind("mod:", 0) == 0; }
std::vector<Entry> OwnEntries() { return entries; }
}
using localstats::entries;

struct RowView { double base = 0; };
[[maybe_unused]] static bool Locked() { return locked; }
[[maybe_unused]] static void ReadSession() { g_session = backendSession; }
static RowView ViewOf(const Row*, bool) { return {}; }
static bool Saved(const Row*, double*, std::string*, bool*) { return false; }
static bool LiveStat(const Row* row) { return !row->Live() && row->statKind == "EntityDelta"; }
static std::string Refusal(const char*) { return "row refused"; }
static void SetError(const Row* row, std::string error) { errors[row] = std::move(error); }
static void ClearError(const Row* row) { errors.erase(row); }
static int WriteLiveRow(const Row* row, const HfValue* value, uint32_t)
{
    writes.emplace_back(row, value ? value->number : -1);
    return row->statKind == "EntityDelta" && (!ready || refuses) ? 0 : HF_APPLIES_RESPAWN;
}

namespace catalog {
#include "startup-swap-catalog.extracted.h"
}
#include "startup-swap.extracted.h"

#ifndef STARTUP_SWAP_EVENTS
static void RegisterSavedSwapReadiness() {}
static void RestoreStartupSwaps() {}
static int ApplyStartupValues(const std::vector<localstats::Entry>& saved, bool)
{ return ApplyModValues(saved, "this machine's", "HellForge refused a saved value"); }
#endif

static std::map<HfEvent, HfEventCallback> callbacks;
static HfEvent happened{};
static bool older;
static int On(HfMod* mod, HfEvent event, HfEventCallback callback, void* user)
{
    if (older) return 1;
    callbacks.emplace(event, callback);
    if (event == happened) callback(mod, event, user);
    return 0;
}

static void Log(HfMod*, const char*, ...) {}
static void Session(HfMod*, HfSession* out) { *out = backendSession; }
static void Boot()
{
    ApplyStartupValues(entries, false);
    g_modRole = HF_SESSION_SOLO;
}
static void Notify(bool available)
{
    ready = available;
#ifdef STARTUP_SWAP_EVENTS
    const auto event = available ? HF_EVENT_ENTITY_DELTA_READY : HF_EVENT_ENTITY_DELTA_UNAVAILABLE;
    callbacks.at(event)(nullptr, event, nullptr);
#endif
    RestoreStartupSwaps();
}

int main(int argc, char** argv)
{
    assert(argc == 2);
    api.log = Log;
    api.on = On;
    api.session = Session;
    Row swap{}, other{};
    swap.category = "weapons"; swap.target = "Fixture Rifle"; swap.key = "ammunition.projectile";
    swap.pick = "projectile"; swap.statKind = "EntityDelta"; swap.type = HF_TYPE_U32;
    other.category = "mod:copied-projectile"; other.target = "Fixture Round"; other.key = "speed";
    other.component = "ProjectileSettings"; other.type = HF_TYPE_F32;
    for (Row* row : {&swap, &other}) g_catalog.byEntry.emplace(row->category + "\t" + row->target + "\t" + row->key, row);
    const localstats::Entry change{catalog::SourceCategory(swap), swap.target, swap.key + ".source/3:modround", 1};
    entries = {change, {other.category, other.target, other.key, 4}};
    g_catalog.modSourceIds.emplace(std::make_pair(HF_KIND_PROJECTILE, "3:modround"), 360);
    const std::string test = argv[1];
    older = test == "older-loader";
#ifdef STARTUP_SWAP_EVENTS
    if (test == "late-ready") { happened = HF_EVENT_ENTITY_DELTA_READY; ready = true; }
#endif
    if (older) ready = true;
    RegisterSavedSwapReadiness();
    Boot();
    if (older)
    {
        assert(writes.size() == 2 && errors.empty() && "older loader must retain the previous restore path");
        std::cout << "PASS saved named Swap: older-loader\n";
        return 0;
    }
    assert(writes.size() == 1 && writes[0].first == &other && "named Swap wrote before the table's terminal event");
    assert(errors.empty() && "waiting is not a refusal");
    if (test == "no-event")
    {
        RestoreStartupSwaps();
        ApplyStartupValues(entries, false);
        RestoreStartupSwaps();
        assert(writes.size() == 2 && writes.back().first == &other && errors.empty());
    }
    else if (test == "unavailable")
    {
        Notify(false);
        assert(writes.size() == 1 && errors.count(&swap) && entries.front().key == change.key);
    }
    else if (test == "permanent-refusal")
    {
        refuses = true;
        Notify(true);
        Notify(true);
        assert(writes.size() == 2 && writes.back().first == &swap && errors.at(&swap) == "row refused");
    }
    else if (test == "source-unloaded")
    {
        g_catalog.modSourceIds.clear();
        Notify(true);
        assert(writes.size() == 1 && errors.count(&swap));
    }
    else if (test == "apply" || test == "preset" || test == "revert" || test == "host-change")
    {
        if (test == "apply") g_modLive.insert(&swap);
        if (test == "preset") entries.front().key = swap.key + ".source/3:modnew";
        if (test == "revert") entries.erase(entries.begin());
        if (test == "host-change") { backendSession.version++; backendSession.role = HF_SESSION_JOINER; locked = true; }
        Notify(true);
        assert(writes.size() == 1 && errors.empty());
    }
    else
    {
        assert(test == "ready" || test == "late-ready");
        g_catalog.modSourceIds[std::make_pair(HF_KIND_PROJECTILE, "3:modround")] = 361;
        Notify(true);
        Notify(true);
        assert(writes.size() == 2 && writes.back().first == &swap && writes.back().second == 361 && errors.empty());
    }
    std::cout << "PASS saved named Swap: " << test << '\n';
}
