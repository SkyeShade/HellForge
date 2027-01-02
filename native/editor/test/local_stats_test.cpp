/* The in-game editor's Local Stats saving (local_stats.cpp) against a mods folder of its own: the mod made when missing,
 * a file the launcher wrote kept as it was apart from the changed fields, removals down to deleting the mod, and a broken
 * file or a held lock refusing the save while keeping the changes for the next one. Usage: local_stats_test.exe */
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <stdio.h>
#include <string>
#include "../local_stats.h"
#include "../mission_time_limit.h"

static int g_failures;
static void Check(bool ok, const char* what) { printf("%s %s\n", ok ? "  ok  " : "  FAIL", what); if (!ok) g_failures++; }

#include "item_preset_store_fixture.h"

static std::string Read(const std::string& path)
{
    std::string text;
    FILE* file = fopen(path.c_str(), "rb");
    if (!file) return "<missing>";
    char buffer[4096];
    size_t n;
    while ((n = fread(buffer, 1, sizeof buffer, file)) > 0) text.append(buffer, n);
    fclose(file);
    return text;
}

static void Write(const std::string& path, const std::string& text)
{
    FILE* file = fopen(path.c_str(), "wb");
    fwrite(text.data(), 1, text.size(), file);
    fclose(file);
}

static bool Exists(const std::string& path) { return GetFileAttributesA(path.c_str()) != INVALID_FILE_ATTRIBUTES; }

static void CopiedDamageSelection(const std::string& mods, const std::string& output, bool sandboxed)
{
    constexpr const char* category = "mod:copied-projectile";
    constexpr const char* target = "mod/projectile/mod.alpha/mod.alpha:cobalt";
    constexpr const char* key = "damage.source/9:mod.donormod.donor:corrosive";
    std::string error;
    localstats::Set(category, target, key, 1, true);
    Check(localstats::Save(mods, &error) && Read(output).find(key) != std::string::npos,
        "the copied projectile's named damage source goes into the existing numeric-entry file or journal");
    Check(localstats::Load(mods, &error), "the editor reloads the saved projectile source");
    auto entries = localstats::EntriesWithPrefix(category, target, "damage.source/");
    Check(entries.size() == 1 && entries.front().key == key && entries.front().value == 1,
        "reload keeps the exact authored identity and no transient ID");
    if (entries.size() != 1) return;
    localstats::Remove(category, target, entries.front().key);
    Check(localstats::Save(mods, &error) && localstats::EntriesWithPrefix(category, target, "damage.source/").empty() &&
        (sandboxed || Read(output).find(key) == std::string::npos), "reset removes the named damage source");
}

static void MissionRewards(const std::string& mods, const std::string& stats, const std::string& modFile)
{
    const char* category = "mod:mission-stats";
    const char* bots = "3:2400000001:5", *bugs = "2:2400000001:5";
    const char* bonus = "mod:operation-stats";
    auto original = Read(stats);
    std::string error;
    double value = 0;
    localstats::Set(category, bots, "light_xp", 0, true);
    localstats::Set(bonus, "3:5", "medals_2", 12, true);
    localstats::Set(category, bots, "forge_credits", 7, true);
    localstats::Set(category, bugs, "forge_credits", 3, true);
    localstats::Set(bonus, "3:5", "forge_credits", 11, true);
    Check(localstats::Save(mods, &error) && localstats::Load(mods, &error) && Read(stats) == original,
        "mission rewards reload from their own file and leave ordinary Local Stats alone");
    Check(localstats::Get(category, bots, "forge_credits", &value) && value == 7, "Automaton Blitz keeps its own reward");
    Check(localstats::Get(category, bugs, "forge_credits", &value) && value == 3, "Terminid Blitz keeps its own reward");
    Check(localstats::Get(bonus, "3:5", "forge_credits", &value) && value == 11, "operation payout is separate");
    const auto personal = Read(modFile);
    localstats::ShowHost("", R"({"format":1,"mod:mission-stats":{"3:2400000001:5":{"light_xp":19}}})");
    Check(localstats::Get(category, bots, "light_xp", &value) && value == 19 &&
        !localstats::Get(bonus, "3:5", "medals_2", &value), "host controls both pages without borrowing local values");
    localstats::ShowOwn();
    Check(localstats::Get(category, bots, "light_xp", &value) && value == 0 &&
        localstats::Get(bonus, "3:5", "medals_2", &value) && value == 12 && Read(modFile) == personal,
        "personal rates including zero return unchanged");
    localstats::Remove(category, bots, "light_xp");
    localstats::Remove(bonus, "3:5", "medals_2");
    localstats::Remove(category, bots, "forge_credits");
    Check(localstats::Save(mods, &error) && localstats::Load(mods, &error) &&
        !localstats::Get(category, bots, "forge_credits", &value) && localstats::Get(category, bugs, "forge_credits", &value) && value == 3,
        "reset removes one mission scope after reload");
    localstats::Remove(category, bugs, "forge_credits");
    localstats::Remove(bonus, "3:5", "forge_credits");
    Check(localstats::Save(mods, &error) && Read(modFile).find(category) == std::string::npos, "reset leaves no mission overrides");
}

static void SandboxMissionTimers(const std::string& mods, const std::string& journal)
{
    using namespace missionlimit;
    const Scope a{3, 390605646, 5}, b{3, 1255258576, 5}, levelSix{3, 390605646, 6};
    constexpr const char* Category = "mod:mission-stats";
    std::string error;
    localstats::Set(Category, Target(a), Key, 765.5, false);
    localstats::Set(Category, Target(b), Key, 1100, false);
    localstats::Set(Category, Target(levelSix), Key, 888, false);
    localstats::Set(Category, Target(a), "extraction_seconds", 9, false);
    Check(localstats::Save(mods, &error) && localstats::Load(mods, &error) &&
        missionlimit::Read(a, localstats::Get) == 765.5f && missionlimit::Read(b, localstats::Get) == 1100 &&
        missionlimit::Read(levelSix, localstats::Get) == 888,
        "sandbox: main timer persists as an independent value for each exact scope");
    localstats::Remove(Category, Target(a), Key);
    double extraction = 0;
    Check(localstats::Save(mods, &error) && localstats::Load(mods, &error) &&
        !missionlimit::Read(a, localstats::Get) && missionlimit::Read(b, localstats::Get) == 1100 &&
        missionlimit::Read(levelSix, localstats::Get) == 888 &&
        localstats::Get(Category, Target(a), "extraction_seconds", &extraction) && extraction == 9 &&
        Read(journal).find("\"remove\": true") != std::string::npos,
        "sandbox: clearing the main limit restores blank without clearing extraction or another scope");
}

int main()
{
    char temp[MAX_PATH];
    GetTempPathA(sizeof temp, temp);
    std::string mods = std::string(temp) + "hellforge-local-stats-test-" + std::to_string(GetCurrentProcessId());
    CreateDirectoryA(mods.c_str(), NULL);
    ItemPresetFixture(hfjson::Wide(mods) + L"\\presets");
    std::string folder = mods + "\\zz.local.stats", stats = folder + "\\hellforge-stats.json", manifest = folder + "\\hellforge-mod.json";
    std::string error;

    /* No Local Stats yet: the mod is made. */
    localstats::Set("weapons", "AR-23 Liberator", "weapon.fire_rate", 1200, false);
    Check(localstats::Pending(), "a change is pending");
    Check(localstats::Save(mods, &error) && !localstats::Pending(), "saved into a new mod");
    Check(Read(stats) == "{\n  \"format\": 1,\n  \"weapons\": {\n    \"AR-23 Liberator\": {\n      \"weapon.fire_rate\": 1200\n    }\n  }\n}\n",
        "the new file holds the change");
    Check(Read(manifest).find("\"editor\": \"hellforge-stats-editor-v1\"") != std::string::npos, "the manifest is the launcher's");

    /* A file the launcher wrote: everything else stays as it was. */
    Write(stats, "{\n  \"format\": 1,\n  \"weapons\": {\n    \"AR-23C Liberator Concussive\": {\n      \"damage.ap_direct\": 10,\n"
        "      \"damage.standard_damage\": 2.50e4\n    },\n    \"AR-23 Liberator\": {\n      \"weapon.fire_rate\": 900,\n"
        "      \"weapon.mag_size\": 45\n    }\n  },\n  \"note\": \"caf\\u00e9 \\\"x\\\"\"\n}\n");
    localstats::Set("weapons", "AR-23 Liberator", "weapon.fire_rate", 640.5, false);
    localstats::Set("weapons", "AR-23 Liberator", "weapon.fire_rate", 750.25, false); /* the latest change of a field wins */
    Check(localstats::Save(mods, &error), "saved over the launcher's file");
    Check(Read(stats) == "{\n  \"format\": 1,\n  \"weapons\": {\n    \"AR-23C Liberator Concussive\": {\n      \"damage.ap_direct\": 10,\n"
        "      \"damage.standard_damage\": 2.50e4\n    },\n    \"AR-23 Liberator\": {\n      \"weapon.fire_rate\": 750.25,\n"
        "      \"weapon.mag_size\": 45\n    }\n  },\n  \"note\": \"caf\xc3\xa9 \\\"x\\\"\"\n}\n", "only the changed field differs");

    /* Removals: the field, then its target, then the mod. */
    localstats::Remove("weapons", "AR-23 Liberator", "weapon.fire_rate");
    localstats::Remove("weapons", "AR-23 Liberator", "weapon.mag_size");
    localstats::Remove("note", "x", "y"); /* not in the file */
    Check(localstats::Save(mods, &error) && Read(stats).find("\"AR-23 Liberator\"") == std::string::npos &&
        Read(stats).find("AR-23C Liberator Concussive") != std::string::npos, "a target with nothing left is removed");
    Write(stats, "{\n  \"format\": 1,\n  \"weapons\": {\n    \"AR-23 Liberator\": {\n      \"weapon.fire_rate\": 900\n    }\n  }\n}\n");
    localstats::Remove("weapons", "AR-23 Liberator", "weapon.fire_rate");
    Check(localstats::Save(mods, &error) && !Exists(folder), "the mod goes when nothing is left");

    /* A broken file is left alone, and the change waits. */
    CreateDirectoryA(folder.c_str(), NULL);
    Write(manifest, "{}");
    Write(stats, "{\n  \"format\": 1,\n  \"weapons\": {\n");
    localstats::Set("weapons", "AR-23 Liberator", "weapon.fire_rate", 1200, false);
    Check(!localstats::Save(mods, &error) && localstats::Pending() && Read(stats) == "{\n  \"format\": 1,\n  \"weapons\": {\n",
        "a broken file is refused and the change kept");
    printf("        (%s)\n", error.c_str());

    /* The launcher saving: the lock is held, the save gives up after a while, and goes through once it is free. */
    Write(stats, "{\n  \"format\": 1\n}\n");
    HANDLE lock = CreateFileA((mods + "\\.hellforge-stats-editor.lock").c_str(), GENERIC_READ | GENERIC_WRITE, 0, NULL, OPEN_ALWAYS, 0, NULL);
    Check(!localstats::Save(mods, &error) && localstats::Pending(), "a held lock is waited for, then the change kept");
    printf("        (%s)\n", error.c_str());
    CloseHandle(lock);
    Check(localstats::Save(mods, &error) && Read(stats).find("\"weapon.fire_rate\": 1200") != std::string::npos, "saved once the lock is free");

    /* A mod's content ("mod:" categories) goes to the editor's own file, never into Local Stats. */
    std::string modFile = mods + "\\mod-stats.json";
    localstats::SetModFile(std::wstring(modFile.begin(), modFile.end()));
    std::string before = Read(stats);
    localstats::Set("mod:you/mod/sentry", "you/mod/sentry", "stratagem.cooldown", 150, false);
    double got = 0;
    Check(localstats::Get("mod:you/mod/sentry", "you/mod/sentry", "stratagem.cooldown", &got) && got == 150, "a mod entry reads back");
    Check(localstats::Save(mods, &error) && Read(stats) == before && Read(modFile).find("\"stratagem.cooldown\": 150") != std::string::npos,
        "a mod entry is saved in the editor's file, Local Stats unchanged");
    localstats::Set("weapons", "AR-23 Liberator", "weapon.fire_rate", 999, false);
    localstats::Set("mod:you/mod/sentry", "you/mod/sentry", "turret.yaw_speed", 30, false);
    Check(localstats::Save(mods, &error) && Read(stats).find("999") != std::string::npos && Read(stats).find("you/mod") == std::string::npos &&
        Read(modFile).find("turret.yaw_speed") != std::string::npos && Read(modFile).find("stratagem.cooldown") != std::string::npos,
        "both saved at once, each to its own file");
    Check(localstats::Load(mods, &error) && localstats::Get("mod:you/mod/sentry", "you/mod/sentry", "turret.yaw_speed", &got) && got == 30,
        "the editor's file is read back with Local Stats");
    localstats::Remove("mod:you/mod/sentry", "you/mod/sentry", "turret.yaw_speed");
    localstats::Remove("mod:you/mod/sentry", "you/mod/sentry", "stratagem.cooldown");
    Check(localstats::Save(mods, &error) && Read(modFile).find("you/mod") == std::string::npos, "mod entries are removed");

    CopiedDamageSelection(mods, modFile, false);
    MissionRewards(mods, stats, modFile);

    /* Joined to a friend's lobby: the host's saved changes are what Get and Entries show; this machine's stay in its file
     * and come back with ShowOwn. */
    double own = 0;
    Check(localstats::Get("weapons", "AR-23 Liberator", "weapon.fire_rate", &own) && own == 999, "this machine's value before joining");
    unsigned version = localstats::Version();
    localstats::ShowHost("{\"format\":1,\"weapons\":{\"AR-23 Liberator\":{\"weapon.recoil\":5}}}",
        "{\"format\":1,\"mod:host/mod/silo\":{\"host/mod/silo\":{\"stratagem.cooldown\":60}}}");
    Check(localstats::ShowingHost() && localstats::Version() != version, "joined: the host's are shown");
    Check(!localstats::Get("weapons", "AR-23 Liberator", "weapon.fire_rate", &got) && localstats::Get("weapons", "AR-23 Liberator", "weapon.recoil", &got) && got == 5 &&
        localstats::Get("mod:host/mod/silo", "host/mod/silo", "stratagem.cooldown", &got) && got == 60, "Get answers with the host's, not this machine's");
    Check(localstats::Entries().size() == 2 && localstats::OwnEntries().size() == 1 && localstats::OwnEntries()[0].value == 999,
        "Entries are the host's; OwnEntries this machine's");
    localstats::ShowHost("", "not json");
    Check(localstats::ShowingHost() && localstats::Entries().empty(), "no host file yet (or a broken one): nothing shown");
    localstats::ShowOwn();
    Check(!localstats::ShowingHost() && localstats::Get("weapons", "AR-23 Liberator", "weapon.fire_rate", &got) && got == 999, "back on its own: this machine's");
    DeleteFileA(modFile.c_str());

    /* Sandboxed (low integrity): each save writes every change saved this session to changes.json; mods/ is only read. */
    std::string sandboxDir = mods + "\\sandbox-stats", journal = sandboxDir + "\\changes.json";
    CreateDirectoryA(sandboxDir.c_str(), NULL);
    localstats::SetSandboxSaveFolder(std::wstring(sandboxDir.begin(), sandboxDir.end()));
    localstats::SetModFile(std::wstring(modFile.begin(), modFile.end()));
    std::string realStats = Read(stats);
    localstats::Set("weapons", "AR-23 Liberator", "weapon.fire_rate", 500, false);
    Check(localstats::Save(mods, &error) && !localstats::Pending() && Read(journal).find("\"value\": 500") != std::string::npos,
        "sandbox: a save writes the change list");
    localstats::Set("weapons", "AR-23 Liberator", "weapon.mag_size", 60, true);
    localstats::Set("mod:you/mod/sentry", "you/mod/sentry", "stratagem.cooldown", 200, true);
    Check(localstats::Save(mods, &error) && Read(journal).find("\"value\": 500") != std::string::npos &&
        Read(journal).find("weapon.mag_size") != std::string::npos && Read(journal).find("stratagem.cooldown") != std::string::npos,
        "sandbox: a second save keeps the first's changes, mod entries among them");
    localstats::Remove("weapons", "AR-23 Liberator", "weapon.fire_rate");
    Check(localstats::Save(mods, &error) && Read(journal).find("\"value\": 500") == std::string::npos &&
        Read(journal).find("\"remove\": true") != std::string::npos, "sandbox: a removal replaces the field's change");
    Check(Read(stats) == realStats && !Exists(modFile), "sandbox: nothing in mods/ was written");
    Check(localstats::Get("weapons", "AR-23 Liberator", "weapon.mag_size", &got) && got == 60 &&
        !localstats::Get("weapons", "AR-23 Liberator", "weapon.fire_rate", &got), "sandbox: the editor shows the saved changes");
    Check(localstats::Load(mods, &error) && localstats::Get("weapons", "AR-23 Liberator", "weapon.mag_size", &got) && got == 60 &&
        localstats::Get("mod:you/mod/sentry", "you/mod/sentry", "stratagem.cooldown", &got) && got == 200 &&
        !localstats::Get("weapons", "AR-23 Liberator", "weapon.fire_rate", &got), "sandbox: read again (the editor opens), the saved changes still show");
    CopiedDamageSelection(mods, journal, true);

    SandboxMissionTimers(mods, journal);
    /* A change list that cannot be written: the changes wait for the next save. */
    std::string blocker = journal + ".ingame.tmp";
    CreateDirectoryA(blocker.c_str(), NULL);
    localstats::Set("weapons", "AR-23 Liberator", "weapon.recoil", 3, false);
    Check(!localstats::Save(mods, &error) && localstats::Pending(), "sandbox: a failed save keeps the change");
    RemoveDirectoryA(blocker.c_str());
    Check(localstats::Save(mods, &error) && Read(journal).find("weapon.recoil") != std::string::npos, "sandbox: saved once it can be written");
    /* Back to normal: saves go to the mods folder again. */
    localstats::SetSandboxSaveFolder(L"");
    localstats::Set("weapons", "AR-23 Liberator", "weapon.fire_rate", 1200, false);
    Check(localstats::Save(mods, &error) && Read(stats).find("1200") != std::string::npos, "sandbox off: saves go to the real mods folder");
    DeleteFileA(journal.c_str()); DeleteFileA(modFile.c_str()); RemoveDirectoryA(sandboxDir.c_str());

    DeleteFileA(stats.c_str()); DeleteFileA(manifest.c_str()); RemoveDirectoryA(folder.c_str());
    DeleteFileA((mods + "\\.hellforge-stats-editor.lock").c_str()); RemoveDirectoryA(mods.c_str());
    printf("%s local stats: %d failure(s)\n", g_failures ? "FAIL" : "PASS", g_failures);
    return g_failures ? 1 : 0;
}
