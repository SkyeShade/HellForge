// Assertions are the acceptance checks even under the optimized Zig test profile.
#undef NDEBUG
#include "../mission_time_limit.h"
#include "../mission_timer_values.h"
#include "../operation_status.h"
#include "../mission_timer_receipt.h"
#include <algorithm>
#include <assert.h>
#include <stdio.h>
#include <cstring>
#include <limits>
#include "../catalog.h"
#include "../mission_pages.h"
#include "../app_badges.h"

using editorapp::EditedBadge;

static_assert(EditedBadge(false, false, "mission", true) == "EDITED");
static_assert(EditedBadge(false, false, "mission", false) == "EDITED");
static_assert(EditedBadge(false, false, "boot", true) == "NEXT BOOT");
static_assert(EditedBadge(false, false, "boot", false) == "NEXT BOOT");
static_assert(EditedBadge(false, false, "debrief", true) == "EDITED");
static_assert(EditedBadge(false, false, "debrief", false) == "NEXT BOOT");
static_assert(EditedBadge(true, false, "boot", true) == "EDITED");
static_assert(EditedBadge(false, true, "boot", false) == "EDITED");

static_assert(!editorapp::ShowApplyTiming("mission"));
static_assert(editorapp::ShowApplyTiming("boot"));
static_assert(editorapp::ShowApplyTiming("debrief"));
static_assert(editorapp::ShowApplyTiming("respawn"));

static const catalog::Row* Field(const catalog::Catalog& catalogue, const char* category, const char* target, const char* key)
{
    const catalog::Row* row = catalogue.Entry(category, target, key);
    assert(row != nullptr);
    return row;
}

static unsigned PageCount(const catalog::Catalog& catalogue, const char* faction, const char* title)
{
    unsigned count = 0;
    for (const auto* object : catalogue.Of("mission-rewards"))
        if (object->faction == faction && object->name == title) ++count;
    return count;
}

static void ScopePages()
{
    catalog::Catalog catalogue;
    const std::vector<missionpages::Scope> scopes = {
        {3, 2400000001u, 4, 6}, {2, 2400000001u, 5, 5}, {3, 2400000001u, 6, 6}, {3, 2400000001u, 9, 9},
        {4, 251, 10, 11}, {3, 251, 10, 11}, {3, 252, 10, 11}, {3, 253, 10, 11}
    };
    const missionpages::Titles names{{2400000001u, "Blitz"}, {251, "Launch ICBM"}, {252, "Destroy Command Bunkers"}};
    missionpages::Add(catalogue, scopes, names);
    assert(catalogue.navs.size() == 2 && catalogue.navs.front().id == "mission-rewards");
    const auto& nav = catalogue.navs.front();
    const std::vector<std::string> filters{"Terminids", "Automatons", "Illuminate"};
    assert(nav.hasFilters && nav.levels && nav.filters == filters && nav.label == "Missions");
    const auto& operations = catalogue.navs.back();
    assert(operations.id == "operation-rewards" && operations.label == "Operations" && operations.levels);
    assert(operations.filters == filters && catalogue.Of(operations.id).size() == filters.size());
    for (auto* object : catalogue.Of(operations.id))
        for (const auto* row : object->rows) assert(row->category == missionpages::OPERATION);
    for (auto* object : catalogue.Of(nav.id))
        for (const auto* row : object->rows) assert(row->category != missionpages::OPERATION);
    assert(PageCount(catalogue, "automatons", "Blitz") == 1);
    assert(PageCount(catalogue, "terminids", "Blitz") == 1);
    assert(PageCount(catalogue, "illuminate", "Blitz") == 0);
    const auto* bot = Field(catalogue, "mod:mission-stats", "3:2400000001:5", "forge_credits");
    const auto* bug = Field(catalogue, "mod:mission-stats", "2:2400000001:5", "forge_credits");
    assert(bot != bug && bot->object != bug->object && bot->link != bug->link);
    const auto* rate = Field(catalogue, missionpages::MISSION, "3:2400000001:5", "light_xp");
    assert(rate->object == bot->object && rate->Whole() && rate->hasBase && rate->base == 5 && rate->min == 0);
    assert(Field(catalogue, missionpages::MISSION, "3:2400000001:5", "reward_percent")->max == 10000);
    assert(Field(catalogue, missionpages::OPERATION, "3:5", "medals_3")->base == 8);
    assert(Field(catalogue, missionpages::MISSION, "3:2400000001:5", "reward_percent")->base == 175);
    assert(Field(catalogue, missionpages::MISSION, "3:2400000001:5", "main_xp")->base == 100);
    assert(Field(catalogue, missionpages::MISSION, "3:2400000001:5", "hive_xp")->base == 222);
    assert(Field(catalogue, missionpages::MISSION, "4:251:11", "medals")->base == 0);
    assert(Field(catalogue, missionpages::MISSION, "4:251:11", "requisition")->base == 2200);
    assert(!catalogue.Entry(missionpages::MISSION, "4:251:11", "light_xp"));
    assert(!catalogue.Entry(missionpages::OPERATION, "3:5", "light_xp"));
    assert(bot->object->id == "missions-automatons/2400000001");
    assert(bot->object->SupportsDifficulty(6) && !bug->object->SupportsDifficulty(6));
    assert(bot->object->SupportsDifficulty(9) && !bot->object->SupportsDifficulty(7));
    assert(catalogue.Siblings(bot).size() == 1 && catalogue.Siblings(bot).front() == bot);
    assert(!catalogue.Entry("mod:mission-stats", "3:2400000001:7", "forge_credits"));
    assert(!catalogue.Entry("mod:mission-stats", "3:2400000001:9", "xp"));
    assert(!catalogue.Entry("mod:mission-stats", "4:251:11", "xp"));
    assert(Field(catalogue, "mod:mission-stats", "4:251:11", "medals")->target == "4:251:11");
    assert(Field(catalogue, "mod:operation-stats", "4:11", "xp")->label == "XP");
    assert(!catalogue.Entry("mod:mission-stats", "3:2400000001:5", "xp"));
    assert(Field(catalogue, "mod:operation-stats", "3:5", "xp")->label == "XP");
    assert(Field(catalogue, "mod:operation-stats", "3:5", "forge_credits")->object->name == "Operation completion");
    assert(!catalogue.Entry("mod:operation-stats", "3:2400000001:5", "forge_credits"));
    for (const auto* key : {"medals", "requisition", "forge_credits", "common_samples", "rare_samples", "super_samples"})
    {
        const auto* row = Field(catalogue, "mod:mission-stats", "3:2400000001:5", key);
        const auto* op = Field(catalogue, "mod:operation-stats", "3:5", key);
        assert(row->hasBase == (row->key != "requisition"));
        assert(row->Whole() && op->hasBase && op->base == 0 && op->Whole());
        assert(op->object->name == "Operation completion" && row->link != op->link);
    }
    assert(!catalogue.Entry("mod:mission-stats", "3:2400000001:5", "duration"));
    const auto* icbm = Field(catalogue, "mod:mission-stats", "3:251:10", "medals");
    const auto* bunkers = Field(catalogue, "mod:mission-stats", "3:252:10", "medals");
    assert(icbm->object != bunkers->object && icbm->link != bunkers->link);
    assert(icbm->object->name == "Launch ICBM" && bunkers->object->name == "Destroy Command Bunkers");
    assert(!catalogue.Entry("mod:mission-stats", "3:253:10", "xp"));
    catalog::Catalog sandboxCatalogue;
    missionpages::Add(sandboxCatalogue, scopes, names, true);
    const auto* botTimer = Field(sandboxCatalogue, "mod:mission-stats", "3:2400000001:5", "extraction_seconds");
    const auto* bugTimer = Field(sandboxCatalogue, "mod:mission-stats", "2:2400000001:5", "extraction_seconds");
    assert(botTimer->link != bugTimer->link && !botTimer->Live() && !botTimer->Whole() && botTimer->hasMax && botTimer->max == 300);
    assert(!sandboxCatalogue.Entry("mod:operation-stats", "3:5", "extraction_seconds"));
    assert(!catalogue.Entry("mod:mission-stats", "3:2400000001:5", "extraction_seconds"));
    assert(!sandboxCatalogue.Entry(missionpages::MISSION, "3:2400000001:5", missionlimit::Key));
    catalog::Catalog provedCatalogue;
    missionpages::Add(provedCatalogue, scopes, names, true, true);
    const auto* time = Field(provedCatalogue, missionpages::MISSION, "3:2400000001:5", missionlimit::Key);
    const auto* extraction = Field(provedCatalogue, missionpages::MISSION, "3:2400000001:5", "extraction_seconds");
    const auto* medal = Field(provedCatalogue, missionpages::MISSION, "3:2400000001:5", "medals");
    assert(medal->label == "Medal bonus" && medal->hasBase && medal->base == 0);
    assert(Field(catalogue, missionpages::OPERATION, "3:5", "medals")->label == "Medals");
    bool sawTiming = false, sawReward = false;
    for (const auto& group : time->object->page)
        for (const auto& part : group.parts)
            for (const auto* row : part.rows)
            {
                if (row == time || row == extraction)
                {
                    assert(group.title == "Difficulty 5: Mission timers" && part.rows.size() == 2);
                    sawTiming = true;
                }
                if (row == medal)
                {
                    assert(group.title == "Difficulty 5: Mission rewards");
                    sawReward = true;
                }
            }
    assert(sawTiming && sawReward);
    for (const auto& object : provedCatalogue.objects)
        for (const auto& group : object->page)
        {
            assert(group.pageLevel && object->SupportsDifficulty(group.pageLevel));
            for (const auto& part : group.parts)
                for (auto* row : part.rows)
                {
                    assert(row->pageLevel == group.pageLevel);
                    assert(std::stoi(row->target.substr(row->target.rfind(':') + 1)) == group.pageLevel);
                }
        }
    assert(time->label == "Mission Time Limit (s)" && !time->hasBase && !time->Live() && !time->Whole());
    assert(time->hasMin && time->min == 60 && time->hasMax && time->max == 2500 && time->link != extraction->link);
    assert(extraction->min == 0 && extraction->max == 300 && catalogue.Siblings(bot).size() == 1);
    assert(time->link != Field(provedCatalogue, missionpages::MISSION, "3:2400000001:4", missionlimit::Key)->link);
    assert(time->link != Field(provedCatalogue, missionpages::MISSION, "2:2400000001:5", missionlimit::Key)->link);
    assert(!provedCatalogue.Entry(missionpages::OPERATION, "3:5", missionlimit::Key));
    assert(!provedCatalogue.Entry(missionpages::MISSION, "3:251:11", missionlimit::Key));
    catalog::Catalog nonSandbox;
    missionpages::Add(nonSandbox, scopes, names, false);
    assert(!nonSandbox.Entry(missionpages::MISSION, "3:2400000001:5", missionlimit::Key));
    assert(missionpages::EnableLaunchTimeLimits(nonSandbox)); /* the game-thread hook became ready after the pages */
    assert(Field(nonSandbox, missionpages::MISSION, "3:2400000001:5", missionlimit::Key));
    assert(!nonSandbox.Entry(missionpages::MISSION, "3:2400000001:5", "extraction_seconds"));
    const size_t rows = catalogue.rows.size();
    missionpages::Add(catalogue, scopes, names);
    assert(catalogue.rows.size() == rows && catalogue.navs.size() == 2 && PageCount(catalogue, "automatons", "Blitz") == 1);
}

static void ExactObjectivePages()
{
    using namespace missionpages;
    catalog::Catalog catalogue;
    const std::vector<Scope> scopes{
        {3, 2400000001u, 4, 11, 1011}, {3, 2400000001u, 4, 4, 1012}, {3, 2400000001u, 4, 4, 1013}};
    const Titles names{{2400000001u, "Shared title"}};
    const Titles labels{{111, "TERMINATE ILLEGAL BROADCAST"}};
    const RoleSnapshot roles{true, {
        {{1011, 1, 3, 4, 11, 2400000001u}, false, {{111, 2}, {112, 3}, {113, 1}, {0xB7199EBD, 0}, {115, 4}}},
        {{1012, 1, 3, 4, 4, 2400000001u}, false, {{111, 1}, {112, 3}, {114, 0}}},
        {{1013, 1, 3, 4, 4, 2400000001u}, true, {{113, 2}, {113, 3}}},
    }};
    Add(catalogue, scopes, names, true, true, &roles, labels);
    assert(Field(catalogue, "mod:mission-objective-xp", "1011:4", "primary")->label == "Main XP override");
    assert(Field(catalogue, "mod:mission-objective-xp", "1012:4", "primary")->target == "1012:4");
    assert(!catalogue.Entry(MISSION, "3:2400000001:4", "xp"));
    const auto* major = Field(catalogue, "mod:mission-objective-xp", "1011:4", "111");
    assert(major->label == "TERMINATE ILLEGAL BROADCAST - XP");
    assert(Field(catalogue, OBJECTIVE, "1011:4", "req_111")->label == "TERMINATE ILLEGAL BROADCAST - requisition");
    assert(Field(catalogue, OBJECTIVE, "1011:4", "primary_req")->Whole());
    assert(InheritedRate(catalogue, *major) == Field(catalogue, MISSION, "3:2400000001:4", "side_xp"));
    assert(InheritedRate(catalogue, *Field(catalogue, OBJECTIVE, "1011:4", "primary"))->base == 100);
    assert(InheritedRate(catalogue, *Field(catalogue, OBJECTIVE, "1011:4", "req_111"))->base == 200);
    assert(!Field(catalogue, MISSION, "3:2400000001:4", "rescue_xp")->unusedRate);
    assert(Field(catalogue, MISSION, "3:2400000001:5", "rescue_xp")->unusedRate);
    assert(Field(catalogue, MISSION, "3:2400000001:5", "eradicate_req")->unusedRate == false);
    const auto& difficulty = major->object->page[2];
    assert(!difficulty.flat && difficulty.parts.size() == 3);
    assert(difficulty.title == "Difficulty 4: Objective overrides - Unknown layout (ID 1011)");
    assert(major->object->page[3].title == "Difficulty 4: Objective overrides - Unknown layout (ID 1012)");
    for (const auto& part : difficulty.parts) assert(!part.fold);
    assert(Field(catalogue, "mod:mission-objective-xp", "1011:4", "112")->label == "Objective 0x00000070 - XP");
    assert(Field(catalogue, "mod:mission-objective-xp", "1012:4", "112")->target == "1012:4");
    assert(!catalogue.Entry("mod:mission-objective-xp", "1012:4", "111"));
    for (auto key : {"113", "114", "115"}) assert(!catalogue.Entry("mod:mission-objective-xp", "1011:4", key));
    assert(!catalogue.Entry("mod:mission-objective-xp", "1011:11", "112"));
    assert(!catalogue.Entry("mod:mission-objective-xp", "1013:4", "113"));
    assert(Field(catalogue, MISSION, "3:2400000001:4", missionlimit::Key));
    assert(Field(catalogue, MISSION, "3:2400000001:4", "extraction_seconds"));
}

static void MissionVariantHeadings()
{
    using namespace missionpages;
    constexpr uintptr_t game = 0x1000000, table = game + 0x3773420;
    constexpr uint32_t title = 144546756, regular = 291963777, city = 3333494768;
    const auto read = [&](uintptr_t at, void* out, size_t bytes) {
        if (at == game + 0x100 || at == game + 0x120)
        {
            const uint8_t layouts[2] = {uint8_t(at == game + 0x100 ? 1 : 3), 2};
            std::memcpy(out, layouts, bytes);
            return true;
        }
        assert(at >= table);
        const auto row = (at - table) / 0x380;
        const auto field = (at - table) % 0x380;
        std::memset(out, 0, bytes);
        if (row > 1) return true;
        auto* dst = static_cast<uint8_t*>(out);
        const auto u32 = [&](size_t pos, uint32_t value) { std::memcpy(dst + pos, &value, 4); };
        if (field == 0x368)
        {
            const uintptr_t ptr = game + (row ? 0x120 : 0x100);
            std::memcpy(dst, &ptr, 8);
            u32(8, row ? 1 : 2);
            return true;
        }
        assert(field == 0);
        u32(0, row ? city : regular);
        dst[4] = 1;
        u32(8, 2);
        u32(0xC, 4);
        u32(0x10, 4);
        u32(0x40, 100);
        u32(0x340, title);
        return true;
    };
    RoleSnapshot roles;
    const auto scopes = Read(game, 0x3773420 + 162 * 0x380, read, &roles);
    catalog::Catalog catalog;
    Add(catalog, scopes, {{title, "Emergency Evacuation"}}, true, false, &roles);
    const auto category = [](const catalog::Object* o, const char* name) -> const catalog::Category& {
        const auto it = std::find_if(o->page.begin(), o->page.end(), [=](const auto& c) { return c.title == name; });
        assert(it != o->page.end());
        return *it;
    };
    const auto* a = Field(catalog, "mod:mission-objective-xp", "291963777:4", "primary");
    const auto* b = Field(catalog, "mod:mission-objective-xp", "3333494768:4", "primary");
    assert(a->object == b->object && a->object->name == "Emergency Evacuation");
    const auto& regularGroup = category(a->object, "Difficulty 4: Objective overrides - Outside cities");
    const auto& cityGroup = category(b->object, "Difficulty 4: Objective overrides - City maps");
    assert(regularGroup.key != cityGroup.key && a->link != b->link);
    assert(regularGroup.parts.front().title == "Main objectives" && cityGroup.parts.front().title == "Main objectives");
    assert(regularGroup.parts.front().rows.front() == a && cityGroup.parts.front().rows.front() == b);
    assert(regularGroup.note.find("Reset follows") != std::string::npos);
    Titles fallback;
    AddMissionTitleFallbacks(fallback, roles, {{100, "Evacuate civilians"}});
    assert(fallback.at(title) == "Evacuate civilians (objective label)");
    fallback.clear();
    AddMissionTitleFallbacks(fallback, roles, {});
    assert(fallback.at(title) == "Mission title unavailable");
    for (auto& role : roles.rows) role.nativeKind = 5;
    fallback.clear();
    AddMissionTitleFallbacks(fallback, roles, {{100, "Raise Flag"}});
    assert(fallback.at(title) == "Tutorial: Raise Flag (objective label)");
}

static void UnlocalizedMissionLabels()
{
    using namespace missionpages;
    constexpr uint32_t title = 0xC25D1132u;
    RoleSnapshot roles{true, {
        {{0x8D997B78u, 1, 2, 1, 10, title}, false, {{0x99D78B2Au, 0}, {0x4AA93FA9u, 1}}, 1}
    }};
    Titles titles;
    AddMissionTitleFallbacks(titles, roles, {});
    assert(titles.at(title) == "TFS / Battery Towers (objective label)");
    roles.rows.front().pairs.back().nativeClass = 3;
    titles.clear();
    AddMissionTitleFallbacks(titles, roles, {});
    assert(titles.at(title) == "Mission title unavailable");
    titles[title] = "Official title";
    AddMissionTitleFallbacks(titles, roles, {{0x99D78B2Au, "Other objective"}});
    assert(titles.at(title) == "Official title");
}

static void DecodeRange()
{
    const missionpages::RawScope row{19, 1, 3, 4, 100, 6};
    missionpages::Scope scope{};
    assert(missionpages::Decode(row, scope));
    assert(scope.faction == 3 && scope.type == 6 && scope.low == 4 && scope.high == 11);
    auto invalid = row;
    invalid.enabled = 0;
    assert(!missionpages::Decode(invalid, scope));
    invalid = row;
    invalid.faction = 223;
    assert(!missionpages::Decode(invalid, scope));
    invalid = row;
    invalid.low = 10;
    invalid.high = 9;
    assert(!missionpages::Decode(invalid, scope));
    invalid = row;
    invalid.title = 0;
    assert(!missionpages::Decode(invalid, scope));
}

static void ReadSupportedRows()
{
    constexpr uintptr_t game = 0x1000000, rva = 0x3773420;
    constexpr size_t stride = 0x380, rows = 162, image = rva + rows * stride;
    unsigned readCount = 0;
    const auto read = [&](uintptr_t at, void* out, size_t bytes) {
        if ((at - game - rva) % stride == 0x368) return false;
        assert(bytes == 0x344 && at == game + rva + readCount * stride);
        std::memset(out, 0, bytes);
        auto* header = (uint8_t*)out;
        const auto write = [&](size_t offset, uint32_t value) { std::memcpy(header + offset, &value, 4); };
        if (++readCount == 1 || readCount == rows)
        {
            write(0, readCount);
            header[4] = 1;
            write(8, readCount == 1 ? 3 : 2);
            write(0xC, 5);
            write(0x10, 7);
            write(0x34, 1); // The common internal kind never becomes the display type.
            write(0x340, 2400000001u);
        }
        return true;
    };
    assert(missionpages::Read(game, image - 1, read).empty() && readCount == 0);
    const auto result = missionpages::Read(game, image, read);
    assert(readCount == rows && result.size() == 2);
    assert(result.front().faction == 3 && result.back().faction == 2);
    assert(result.front().type == 2400000001u && result.back().type == 2400000001u);
    assert(result.front().low == 5 && result.front().high == 7);
    readCount = 0;
    assert(missionpages::Read(game, image, [&](uintptr_t at, void* out, size_t bytes) {
        return readCount < 1 && read(at, out, bytes);
    }).empty()); // A partial table must not create partially valid pages.
}

static void ReadIndexedTitles()
{
    uint32_t raw[15] = {0x544d4648, 0x00584449, 1, 25480438, 3, 60, 55, 60, 4, 71, 64, 5, 2400000001u, 69, 5};
    std::vector<uint8_t> data(sizeof raw + 14);
    memcpy(data.data(), raw, sizeof raw);
    memcpy(data.data() + 60, "ZeroOtherBlitz", 14);
    const std::vector<missionpages::Scope> scopes{{3, 2400000001u, 5, 5}, {2, 2400000001u, 5, 5}, {3, 80, 5, 5}};
    int reads = 0;
    auto reader = [&](size_t at, void* out, size_t len) {
        reads++;
        if (at > data.size() || len > data.size() - at) return false;
        memcpy(out, data.data() + at, len);
        return true;
    };
    auto names = missionpages::ReadTitleIndex(data.size(), scopes, reader);
    assert(names.size() == 1 && names.at(2400000001u) == "Blitz" && reads <= 6);
    constexpr uintptr_t game = 0x1000000, objectiveTable = 0x32ef870;
    constexpr size_t objectiveBytes = 0xa0 * 0x99;
    const auto objectiveKeys = missionpages::ReadObjectiveTitleKeys(game, objectiveTable + objectiveBytes, [&](uintptr_t at, void* out, size_t len) {
        assert(at == game + objectiveTable && len == objectiveBytes);
        auto* bytes = (uint8_t*)out;
        memset(bytes, 0, len);
        const uint32_t code = 111, title = 71;
        memcpy(bytes + 0xa0, &code, sizeof code);
        memcpy(bytes + 0xa0 + 0x34, &title, sizeof title);
        return true;
    });
    missionpages::Titles objectiveTitles;
    assert(missionpages::ReadTitleIndex(data.size(), scopes, reader, objectiveKeys, &objectiveTitles) == names);
    assert(objectiveTitles.size() == 1 && objectiveTitles.at(111) == "Other");
    uint32_t invalid = 90;
    memcpy(data.data() + 64 - 12, &invalid, 4);
    assert(missionpages::ReadTitleIndex(data.size(), scopes, reader).empty());
    data[12] = 0;
    assert(missionpages::ReadTitleIndex(data.size(), scopes, reader).empty());
}

static void ExtractionLayer()
{
    using namespace missiontimer;
    Layer layer;
    int writes = 0;
    float effective = 120;
    const auto set = [&](std::optional<float> seconds) {
        ++writes;
        effective = seconds.value_or(120.0f);
        return WriteResult::Verified;
    };
    auto a = Decode("2:active:13:0:3:8:987:11111111111111111111111111111111");
    auto b = Decode("2:active:13:0:3:8:987:22222222222222222222222222222222");
    assert(a && b && a->generation != b->generation && a->title == b->title);
    assert(!Decode("2:closed") && !Decode("2:hover:13:0:3:8:987:11111111111111111111111111111111"));
    layer.Update({}, 99.0f, set); assert(writes == 0);
    layer.Update(a, {}, set); assert(writes == 0);
    layer.Update(a, 12.0f, set); assert(effective == 12 && writes == 1);
    layer.Update(a, 12.0f, set); assert(writes == 1);
    layer.Update({}, {}, set); assert(effective == 120 && writes == 2);
    layer.Update(a, 5.0f, set); assert(writes == 2);
    layer.Update(b, 16.0f, set); assert(effective == 16 && writes == 3);
    layer.Update(b, {}, set); assert(effective == 120 && writes == 4);
    puts("PASS: confirmed generations, blank, same-tuple retry, abort, duplicate no-write, owner restoration");
}

static void ExtractionOutcomeLog()
{
    using namespace missiontimer;
    Layer layer;
    std::vector<Outcome> events;
    auto report = [&](Outcome event) { events.push_back(event); };
    auto active = Decode("2:active:13:0:3:8:987:11111111111111111111111111111111");
    auto second = Decode("2:active:13:0:3:8:987:22222222222222222222222222222222");
    int writes = 0;
    bool allowRestore = false, allowApply = true;
    auto write = [&](std::optional<float> seconds) {
        ++writes;
        return (seconds ? allowApply : allowRestore) ? WriteResult::Verified : WriteResult::Refused;
    };
    layer.Update({}, {}, write, report);
    layer.Update(active, {}, write, report);
    layer.Update(active, {}, write, report);
    layer.Update(active, 7.0f, write, report);
    layer.Update(active, 7.0f, write, report);
    layer.Update({}, {}, write, report);
    layer.Update({}, {}, write, report);
    assert((events == std::vector<Outcome>{Outcome::ReceiptStock, Outcome::Applied, Outcome::RestoreRetry}));
    assert(writes == 3);
    allowRestore = true;
    layer.Update({}, {}, write, report);
    layer.Update(active, 7.0f, write, report); // duplicate generation remains ignored
    assert(writes == 4 && events.back() == Outcome::Restored);
    allowApply = false;
    layer.Update(second, 0.0f, write, report);
    layer.Update(second, 0.0f, write, report);
    assert(writes == 6 && events.size() == 6 && events[4] == Outcome::ReceiptOverride && events[5] == Outcome::ApplyRefused);
    allowApply = true;
    layer.Update(second, 0.0f, write, report);
    layer.Update(second, 0.0f, write, report);
    assert(writes == 7 && events.size() == 7 && events.back() == Outcome::Applied);
    layer.Update({}, {}, write, report);
    layer.Update(second, 0.0f, write, report);
    assert(writes == 8 && events.size() == 8 && events.back() == Outcome::Restored);
    assert(!strcmp(OutcomeLabel(Outcome::ApplyRefused), "apply_refused"));
}

static void ExtractionUnverifiedCleanup()
{
    using namespace missiontimer;
    Layer layer;
    std::vector<Outcome> events;
    int clears = 0;
    float effective = 120;
    const auto set = [&](std::optional<float> seconds) {
        if (!seconds && ++clears < 3) return false;
        effective = seconds.value_or(120.0f);
        return true;
    };
    const auto write = [&](std::optional<float> seconds) {
        return WriteChecked(seconds, set, [](float) { return false; });
    };
    const auto report = [&](Outcome outcome) { events.push_back(outcome); };
    const auto deployment = Decode("2:active:13:0:3:8:987:11111111111111111111111111111111");
    layer.Update(deployment, 12.0f, write, report);
    assert(clears == 1 && effective == 12);
    layer.Update({}, {}, write, report);
    assert(clears == 2 && effective == 12 && events.back() == Outcome::RestoreRetry);
    layer.Update({}, {}, write, report);
    layer.Update({}, {}, write, report);
    assert(clears == 3 && effective == 120);
    assert((events == std::vector<Outcome>{Outcome::ReceiptOverride, Outcome::ApplyRefused, Outcome::RestoreRetry, Outcome::Restored}));
}

static void ExtractionScopeLog()
{
    missiontimer::ScopeTrace trace;
    assert(!trace.Observe(false, false));
    assert(!strcmp(trace.Observe(true, false), "scope=local outcome=local_receipt_feed_unavailable"));
    assert(!trace.Observe(true, false)); // repeated missing-feed observations do not spam
    assert(!trace.Observe(false, false));
    assert(!strcmp(trace.Observe(true, true), "scope=local outcome=local_receipt_waiting"));
    assert(!trace.Observe(true, true));
    assert(!trace.Observe(false, true));
    assert(!strcmp(trace.Observe(true, true), "scope=local outcome=local_receipt_waiting"));
    assert(!strcmp(trace.Unavailable(), "scope=unknown outcome=local_receipt_api_unavailable"));
    assert(!trace.Unavailable());
}

static void MissionTimeLimit()
{
    using namespace missionlimit;
    const Scope hover{3, 390605646, 5}, committed{3, 1255258576, 5};
    const Scope levelSix{3, committed.title, 6}, otherFaction{2, committed.title, 5};
    using Fields = std::map<std::string, double>;
    std::map<std::string, Fields> saved{
        {Target(hover), {{Key, 601}}},
        {Target(committed), {{Key, 842}, {"extraction_seconds", 9}}},
        {Target(levelSix), {{Key, 1092}}}
    };
    const auto get = [&](const std::string& category, const std::string& target, const std::string& key, double* result) {
        assert(category == missionpages::MISSION);
        const auto row = saved.find(target);
        if (row == saved.end()) return false;
        const auto value = row->second.find(key);
        if (value == row->second.end()) return false;
        *result = value->second;
        return true;
    };

    assert(Read(hover, get) == 601 && Read(committed, get) == 842);
    assert(Read(levelSix, get) == 1092 && !Read(otherFaction, get));
    assert(!Read({0, committed.title, 5}, get) && !Read({3, 0, 5}, get) && !Read({3, committed.title, 12}, get));
    for (const auto value : {59.0, 2501.0, std::numeric_limits<double>::infinity(), std::numeric_limits<double>::quiet_NaN()})
    {
        saved[Target(committed)][Key] = value;
        assert(!Read(committed, get));
    }
    saved[Target(committed)][Key] = 60;
    assert(Read(committed, get) == 60);
    saved[Target(committed)][Key] = 2500;
    assert(Read(committed, get) == 2500);
    saved[Target(committed)][Key] = 842;

    // Synthetic launch boundary only. The native consumer must prove when it can supply this committed scope.
    struct Timers { float mission, extraction; };
    const Timers shared{2400, 120};
    std::optional<Scope> pending;
    const auto spawn = [&]() {
        Timers instance = shared;
        if (!pending) return instance;
        const Scope active = *pending;
        pending.reset();
        if (auto limit = Read(active, get)) instance.mission = *limit;
        return instance;
    };
    pending = committed;
    const auto instance = spawn();
    assert(instance.mission == 842 && instance.extraction == 120 && shared.mission == 2400);
    assert(saved[Target(committed)]["extraction_seconds"] == 9 && spawn().mission == 2400);
    pending = hover;
    const auto sibling = spawn();
    assert(sibling.mission == 601 && instance.mission == 842 && sibling.extraction == 120);
    pending = committed;
    pending.reset();
    assert(spawn().mission == 2400);
    pending = committed;
    assert(spawn().mission == 842);
    saved[Target(committed)].erase(Key);
    pending = committed;
    assert(spawn().mission == 2400 && saved[Target(committed)]["extraction_seconds"] == 9);
    puts("PASS: scoped mission time limits, invalid bounds, stock blank, and synthetic launch selection/retry/isolation");
}

static void LocalRoleSnapshot()
{
    using namespace missionpages;
    const std::string session = "01010101010101010101010101010101";
    RoleSnapshot snapshot{true, {
        {{1, 1, 3, 2, 3, 2}, false, {{7, 0}, {8, 3}}},
        {{2, 1, 1, 2, 3, 4}, false, {{1, 0}}},
        {{3, 1, 3, 11, 11, 4}, false, {{1, 0}}},
        {{4, 1, 3, 4, 4, 4}, false, {{1, 7}}},
        {{5, 1, 3, 5, 5, 6}, true, {{2, 0}, {2, 3}}},
    }};
    assert(EncodeRoleSnapshot(snapshot, session) ==
        "v2 01010101010101010101010101010101 25480438 loaded_candidates\n"
        "1 2 3 2 3 0 00000007:00000000,00000008:00000003\n"
        "3 4 3 11 11 0 -\n"
        "4 4 3 4 4 0 -\n"
        "5 6 3 5 5 1 00000002:00000000,00000002:00000003\nend 4\n");
    assert(EncodeRoleSnapshot(snapshot, "wrong-run").empty());
    snapshot.complete = false;
    assert(EncodeRoleSnapshot(snapshot, session).empty());
}

// The shipped loader plan has no HiveMind component entry. No get_live is supplied.
static void NamedDirectorTimes()
{
    using namespace missiontimer;
    static HfHiveMind record{};
    HfApi api{};
    api.size = sizeof api;
    api.version = HF_MOD_SDK_VERSION;
    const HfApi* host = &api;
    auto* mod = reinterpret_cast<HfMod*>(&host);
    api.function = [](HfMod*, const char* name) -> uintptr_t {
        assert(!strcmp(name, "HiveMindDefinition"));
        HfFn_HiveMindDefinition fn = [](uint64_t id) -> uint8_t* {
            return id == Director(2, 1) ? reinterpret_cast<uint8_t*>(&record) : nullptr;
        };
        return reinterpret_cast<uintptr_t>(fn);
    };
    api.read = [](uintptr_t at, void* out, size_t n) {
        assert(at == uintptr_t(&record.mission_duration) && n == sizeof(float));
        memcpy(out, &record.mission_duration, n);
        return 0;
    };
    DirectorTimes times;
    record.mission_duration = 2400;
    times.Warm();
    times.Update(mod);
    assert(times.Get(Director(2, 1)) == 2400 && times.Get(Director(3, 1)) == 0);
    record.mission_duration = 900;
    times.Update(mod);
    assert(times.Get(Director(2, 1)) == 900);
    api.function = [](HfMod*, const char*) -> uintptr_t { return 0; };
    times.Update(mod);
    assert(times.Get(Director(2, 1)) == 0);
}

static void TimerValues()
{
    using namespace missiontimer;
    assert(Director(2, 1) == 0xD47AFFEE94BD098FULL && Director(3, 2) == 0x014814C021721D41ULL);
    assert(Director(4, 8) == 0x74DF12368C8F2B4AULL && !Director(3, 5) && !Director(1, 1));
    uint64_t holder = 100, table = 200, arrays[] = {300, 1, 400, 1, 500, 1, 600, 1, 700, 4};
    uint64_t slot[] = {33, 0};
    uint32_t delta[] = {1, 0}, component[] = {212, 0, 1}, member[] = {116, 4, 0};
    float special = 1200, seconds = 2400;
    const std::map<uintptr_t, const void*> data{{1 + 0x346BF98, &holder}, {100 + 0xF12E98, &table}, {200, arrays},
        {300, slot}, {400, delta}, {500, component}, {600, member}, {700, &special}};
    auto read = [&](uintptr_t at, void* out, size_t n) {
        auto found = data.find(at);
        if (found == data.end()) return false;
        std::memcpy(out, found->second, n);
        return true;
    };
    assert(MissionDuration(1, 0, seconds, read) && seconds == 2400);
    assert(MissionDuration(1, 33, seconds, read) && seconds == 1200);
    assert(!MissionDuration(1, 34, seconds, read));
    member[2] = 4;
    assert(!MissionDuration(1, 33, seconds, read));
    member[0] = 496;
    seconds = 900;
    assert(MissionDuration(1, 33, seconds, read) && seconds == 900);
}

static void OperationMedalLabels()
{
    using namespace operationstatus;
    constexpr uintptr_t panel = 0x1C6F70;
    static char mission[] = "a645a62d-595c-43b4-b401-beafd97e486c";
    static uint32_t count = 2;
    static uint32_t values[3] = {2, 4, 9};
    Receipt receipt{{'H','F','M','1'}, {}, {{111, 20}, {222, 40}, {333, 0}}};
    memcpy(receipt.mission, mission, 36);
    const std::string_view bytes(reinterpret_cast<const char*>(&receipt), sizeof receipt);
    auto read = [](uintptr_t address, void* out, size_t size) {
        if (address == 0x130780 && size == 37) { memcpy(out, mission, size); return 0; }
        if (size != 4) return 1;
        uint32_t value;
        if (address == panel + 0x6A90) value = count;
        else if (address == panel + 0x4A40) value = 111;
        else if (address == panel + 0x5888) value = 222;
        else if (address == panel + 0x66D0) value = 333;
        else return 1;
        memcpy(out, &value, size);
        return 0;
    };
    auto set = [](void* element, uint32_t name, uint32_t value, uint32_t flags) {
        const auto offset = uintptr_t(element) - panel - 0x44C8;
        assert(name == 0xAB2A7B35 && !flags && offset % 0xE48 == 0 && offset / 0xE48 < 3);
        values[offset / 0xE48] = value;
    };
    assert(Apply(panel, bytes, read, set) == 2 && values[0] == 20 && values[1] == 40 && values[2] == 9);
    count = 3;
    assert(Apply(panel, bytes, read, set) == 3 && values[2] == 0);
    receipt.slots[1] = {444, 99};
    assert(Apply(panel, bytes, read, set) == 2 && values[1] == 40);
    count = 4;
    assert(!Apply(panel, bytes, read, set));
    count = 2;
    receipt.mission[0] = 'b';
    assert(!Apply(panel, bytes, read, set));
    assert(!Apply(panel, bytes.substr(1), read, set));
    puts("Operation Status: credited wins, zero, stale mission, wrong badge and bounds passed");
}

int main()
{
    OperationMedalLabels();
    LocalRoleSnapshot();
    ExtractionLayer();
    ExtractionOutcomeLog();
    ExtractionUnverifiedCleanup();
    ExtractionScopeLog();
    NamedDirectorTimes();
    TimerValues();
    MissionTimeLimit();
    ReadIndexedTitles();
    ScopePages();
    ExactObjectivePages();
    MissionVariantHeadings();
    UnlocalizedMissionLabels();
    DecodeRange();
    ReadSupportedRows();
    puts("mission pages: faction, mission title, difficulty, operation bonuses and stock fallback passed");
    return 0;
}
