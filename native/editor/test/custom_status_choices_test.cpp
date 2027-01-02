#include "../catalog.h"
#include "hellforge_mod.h"
#include <cstddef>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>
#include "../custom_status_settings.h"

static HfContent Status(uint64_t id, const char* mod, const char* name, const char* title)
{
    HfContent item{};
    item.size = sizeof item;
    item.id = id;
    item.kind = HF_KIND_CUSTOM_STATUS;
    item.mod = mod;
    item.name = name;
    item.title = title;
    return item;
}

static bool Check(bool condition, const char* message)
{
    if (!condition) std::fprintf(stderr, "%s\n", message);
    return condition;
}

static bool NamedOptions()
{
    catalog::Catalog c;
    c.references["status"].push_back({5, "Stock effect", "", "", "", {}, 0, {}});
    HfContent a = Status(5, "mod.alpha", "mod.alpha:ward", "Guard");
    HfContent b = Status(17, "mod.beta", "mod.beta:ward", "Guard");
    HfContent prior = Status(18, "mod.prior", "mod.prior:legacy", "Read outside old ABI");
    prior.size = offsetof(HfContent, title);
    c.SyncCustomStatusChoices({a, b, prior, Status(19,"mod.alpha","mod.alpha:malformed:ward","Excluded"),
        Status(20,"mod.wrong","mod.alpha:wrong-owner","Excluded"),
        Status(21,"mod.alpha","mod.alpha:","Excluded")});
    auto* first = c.CustomStatus("mod.alpha:ward");
    auto* second = c.CustomStatus("mod.beta:ward");
    auto* legacy = c.CustomStatus("mod.prior:legacy");
    bool ok = Check(first && second && first->label == "Guard" && second->label == "Guard" &&
        first->owner == "mod.alpha" && second->owner == "mod.beta",
        "Both same-label options keep distinct owner/name identities");
    ok &= Check(c.Reference("status", 5) && c.Reference("status", 5)->label == "Stock effect" &&
        c.references.at("status").size() == 1, "A custom live handle does not alias a native numeric option");
    ok &= Check(legacy && legacy->label == "legacy", "An old ABI cannot read title and falls back to its name");
    ok &= Check(!c.CustomStatus("mod.alpha:malformed:ward") && !c.CustomStatus("mod.alpha:wrong-owner") &&
        !c.CustomStatus("mod.alpha:") && !c.CustomStatus("MOD.alpha:ward"), "Reject malformed identities and case aliases");
    a.id = 17;
    b.id = 5;
    a.title = "Updated title";
    c.SyncCustomStatusChoices({b, a});
    first = c.CustomStatus("mod.alpha:ward");
    second = c.CustomStatus("mod.beta:ward");
    ok &= Check(first && second && first->label == "Updated title" && second->label == "Guard" &&
        first->definitionId == 17 && second->definitionId == 5,
        "Restart or refresh resolves the same authored effects after handles swap");
    c.SyncCustomStatusChoices({b});
    ok &= Check(!c.CustomStatus("mod.alpha:ward") && c.CustomStatus("mod.beta:ward"),
        "Unloaded definition is missing, not rebound to a different owner");
    c.SyncCustomStatusChoices({a, b, Status(7, "mod.alpha", "mod.alpha:ward", "Ambiguous")});
    ok &= Check(!c.CustomStatus("mod.alpha:ward") && c.CustomStatus("mod.beta:ward"),
        "Conflicting active declarations refuse only the ambiguous identity");
    return ok;
}

static bool Settings()
{
    using namespace customstatus;
    hfjson::Value doc;
    std::string error;
    const std::string fixture = R"({
        "ui_scale": 1.25,
        "mounts": {"left": 7},
        "custom_status_overrides": [
            {"delivery":"hit","stock_source":14,"slot":0,"name":"mod.alpha:ward","strength":0.25},
            {"delivery":"beam","stock_source":14,"slot":0,"name":"mod.alpha:ward","strength":0.25},
            {"delivery":"arc","stock_source":14,"slot":0,"name":"mod.beta:ward","strength":1},
            {"delivery":"spray","stock_source":"0xfe00112233445566","slot":0,"name":"mod.alpha:ward","strength":2},
            {"delivery":"spray","stock_source":"0xfe00112233445567","slot":0,"name":"mod.beta:ward","strength":4},
            {"delivery":"spray","mod_source":"mod.copy:flamer","slot":0,"name":"mod.alpha:ward","strength":1},
            {"delivery":"spray","stock_source":14,"slot":0,"name":"mod.alpha:ward","strength":1},
            {"delivery":"beam","stock_source":"0xfe00112233445566","slot":0,"name":"mod.beta:ward","strength":1},
            {"delivery":"splash","stock_source":14,"slot":0,"name":"mod.beta:ward","strength":1.5},
            {"delivery":"area","stock_source":14,"slot":0,"name":"","strength":0},
            {"delivery":"native-area","stock_source":14,"slot":0,"name":"mod.alpha:ward","strength":2},
            {"delivery":"native-area","mod_source":"mod.copy:field","slot":0,"name":"mod.missing:ward","strength":0.25},
            {"delivery":"area","stock_source":14,"slot":1,"name":"mod.missing:ward","strength":1},
            {"delivery":"hit","mod_source":"mod.copy:round","slot":1,"name":"mod.beta:ward","strength":1},
            {"delivery":"splash","stock_source":52,"slot":2,"name":"mod.alpha:ward","strength":1},
            {"delivery":"splash","stock_source":52,"slot":2,"name":"mod.beta:ward","strength":1},
            {"delivery":"splash","stock_source":53,"slot":2,"name":"mod.alpha:ward","strength":1},
            {"delivery":"splash","stock_source":53,"slot":2,"name":"invalid","strength":1},
            {"delivery":"splash","stock_source":54,"slot":2,"name":"invalid","strength":1},
            {"delivery":"splash","stock_source":54,"slot":2,"name":"mod.beta:ward","strength":1},
            {"delivery":"splash","stock_source":14,"slot":3,"name":"not-qualified","strength":1},
            {"delivery":"unknown","stock_source":14,"slot":0,"name":"mod.alpha:ward","strength":1},
            {"delivery":"area","stock_source":14,"slot":4,"name":"mod.alpha:ward","strength":1},
            {"delivery":"hit","stock_source":14,"slot":3,"name":"mod.alpha:ward","name":"mod.beta:ward","strength":1},
            {"delivery":"hit","stock_source":14,"mod_source":"mod.copy:round","slot":1,"name":"mod.alpha:ward","strength":1}
        ]
    })";
    if (!Check(hfjson::Parse(fixture, &doc, &error), "The persisted fixture is JSON")) return false;

    const Target hit{Delivery::Hit, uint32_t(14), 0};
    const Target splash{Delivery::Splash, uint32_t(14), 0};
    const Target area{Delivery::Area, uint32_t(14), 0};
    const Target missing{Delivery::Area, uint32_t(14), 1};
    const Target native{Delivery::NativeArea, uint32_t(14), 0};
    const Target copiedField{Delivery::NativeArea, std::string("mod.copy:field"), 0};
    const Target round{Delivery::Hit, std::string("mod.copy:round"), 1};
    auto held = ReadOverrides(doc);
    if (!Check(held.size() == 12, "Delivery namespaces are independent and spray resource hex is lossless")) return false;
    bool ok = Check(held.at(hit).name == "mod.alpha:ward" && held.at(hit).strength == 0.25f &&
        held.at(splash).name == "mod.beta:ward" && held.at(splash).strength == 1.5f &&
        held.at(area).name.empty() && held.at(area).strength == 0,
        "Hit, splash and area are separate targets even if IDs and slot match");
    ok &= Check(held.at(native).name == "mod.alpha:ward" && held.at(native).strength == 2 &&
        held.at(copiedField).name == "mod.missing:ward" && held.at(copiedField).strength == 0.25f,
        "Native area stores the exact stock or qualified copied source independently of managed area");
    ok &= Check(held.at(missing).name == "mod.missing:ward" && held.at(round).name == "mod.beta:ward",
        "Missing definitions remain stored and mod-owned sources use qualified names");
    const Target ambiguous{Delivery::Splash, uint32_t(52), 2};
    const Target malformedLater{Delivery::Splash, uint32_t(53), 2};
    const Target malformedFirst{Delivery::Splash, uint32_t(54), 2};
    ok &= Check(!held.count(ambiguous) && !held.count(malformedLater) && !held.count(malformedFirst),
        "Duplicate rows cannot select either value even if just one is malformed");
    ok &= Check(WriteOverrides(doc, held), "A bounded valid override set can be saved");
    hfjson::Value replay;
    ok &= Check(hfjson::Parse(hfjson::Write(doc), &replay, &error), "Reparse saved editor settings");
    auto restored = ReadOverrides(replay);
    ok &= Check(restored.size() == 12 && hfjson::Write(replay).find("0xfe00112233445566") != std::string::npos &&
        hfjson::Write(replay).find("0xfe00112233445567") != std::string::npos && hfjson::Write(replay).find("native-area") != std::string::npos &&
        restored.at(round).name == "mod.beta:ward" && restored.at(native).name == "mod.alpha:ward" &&
        restored.at(area).name.empty() && restored.at(copiedField).name == "mod.missing:ward" &&
        replay.GetNumber("ui_scale") == 1.25 && replay.Find("mounts")->GetNumber("left") == 7,
        "Stable custom bindings roundtrip without modifying stock settings");
    held.erase(hit);
    ok &= Check(WriteOverrides(doc, held) && !ReadOverrides(doc).count(hit) && ReadOverrides(doc).count(area),
        "Removing a saved override does not turn into an explicit empty override or reset neighbors");
    const std::string before = hfjson::Write(doc);
    held.at(round).strength = -1;
    ok &= Check(!WriteOverrides(doc, held) && hfjson::Write(doc) == before,
        "A refused write leaves the entire settings object unchanged");
    held.at(round).strength = 1;
    doc.At("large") = hfjson::Value::MakeString(std::string(64 << 10, 'x'));
    const auto large = hfjson::Write(doc);
    ok &= Check(!WriteOverrides(doc, held) && hfjson::Write(doc) == large,
        "Settings are limited as a whole before adding custom status data");
    hfjson::Value malformed;
    ok &= Check(hfjson::Parse(R"({"ui_scale":1.25,"custom_status_overrides":"invalid"})", &malformed, &error) &&
        ReadOverrides(malformed).empty() && malformed.GetNumber("ui_scale") == 1.25,
        "A malformed field does not replace or change unrelated settings");
    return ok;
}

static bool SingleSlotSettings()
{
    using namespace customstatus;
    hfjson::Value doc;
    if (!hfjson::Parse(R"({"unknown":{"keep":9},"custom_status_overrides":[
        {"delivery":"hit","stock_source":31,"slot":0,"mode":"stock","stock_status":4,"strength":2.5},
        {"delivery":"hit","stock_source":31,"slot":1,"mode":"empty","strength":0},
        {"delivery":"hit","stock_source":31,"slot":2,"mode":"inherit","strength":0},
        {"delivery":"hit","stock_source":31,"slot":3,"mode":"custom","name":"fixture.amber:mark","strength":2.5},
        {"delivery":"splash","stock_source":17,"slot":0,"name":"fixture.old:ward","strength":1.25},
        {"delivery":"splash","stock_source":17,"slot":1,"name":"","strength":0},
        {"delivery":"arc","stock_source":17,"slot":0,"mode":"stock","stock_status":4,"name":"fixture.both:bad","strength":2},
        {"delivery":"native-area","stock_source":17,"slot":0,"mode":"stock","stock_status":4,"strength":2}
    ]})", &doc, nullptr)) return false;
    auto rows = ReadOverrides(doc);
    if (!Check(rows.size() == 7, "Keep one choice per mixed slot and reject a second identity")) return false;
    const Target native{Delivery::NativeArea, uint32_t(17), 0};
    auto choice = rows.find(native);
    bool ok = Check(choice != rows.end() && choice->second.choice == SlotChoice::Stock &&
        choice->second.stock == 4 && choice->second.strength == 2 && choice->second.name.empty(),
        "The native field slot retains just the selected stock effect and buildup");
    ok &= Check(WriteOverrides(doc, rows), "Write one tagged choice per slot");
    const auto reread = ReadOverrides(doc);
    const auto saved = reread.find(native);
    ok &= Check(saved != reread.end() && saved->second.choice == SlotChoice::Stock &&
        saved->second.stock == 4 && saved->second.strength == 2, "Native field stock choice survives save and reload");
    auto out = hfjson::Write(doc);
    ok &= Check(out.find(R"("stock_status": 4)") != std::string::npos &&
        out.find("inherit") != std::string::npos && out.find("fixture.old:ward") != std::string::npos &&
        out.find("fixture.both:bad") == std::string::npos && out.find("unknown") != std::string::npos,
        "Tagged choices and still-legacy neighbors round-trip without flattening unrelated settings");
    return ok;
}

int main()
{
    bool ok = NamedOptions();
    ok &= SingleSlotSettings();
    return Settings() && ok ? 0 : 1;
}
