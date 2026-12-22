/* Extra Local Stats harness checks: item snapshots are separate from stats and whole-editor presets. */
#pragma once
#include <chrono>
#include <limits>
#include "../item_preset_store.h"

namespace { void ItemPresetStressFixture(const std::wstring&); }

static void ItemPresetSandboxFixture(const std::wstring& root)
{
    using namespace editorapp::itempresets;
    const std::string item = "weapons/sandbox";
    Store store(root, item, true);
    Preset preset;
    std::string error;
    const std::vector<Field> fields{{"weapons", "sandbox", "damage.standard_damage", 125}};
    Check(store.Save("To delete", fields, &preset, &error), "sandboxed item preset is saved normally");
    const std::wstring folder = LongPath(root) + L"\\items\\" + ItemSegment(item);
    const std::wstring id(preset.id.begin(), preset.id.end());
    std::string before, after;
    const std::wstring live = folder + L"\\p-" + id + L".json", deleted = folder + L"\\d-" + id + L".json";
    Check(hfjson::ReadFile(live, &before) && store.Delete(preset.id) && !store.Read(preset.id, &preset) && store.List().empty(),
        "sandbox delete atomically hides the preset");
    Check(hfjson::ReadFile(deleted, &after) && after == before && !store.Delete(preset.id),
        "sandbox delete retains the original document as one nonreplacing tombstone");
    DeleteFileW(deleted.c_str());
    DeleteFileW((folder + L"\\write.lock").c_str());
    RemoveDirectoryW(folder.c_str());
}

static void ItemPresetValidationFixture(const std::wstring& root)
{
    using namespace editorapp::itempresets;
    Store store(root, "test-validation");
    Preset preset;
    std::string error;
    const Field f{"weapons", "test", "damage.standard_damage", 125};
    std::vector<Field> tooMany(MAX_FIELDS + 1, f);
    Check(!store.Save("Too many", tooMany, &preset, &error) && error.find("4096") != std::string::npos,
        "report the actual field-count limit instead of a missing applied edit");
    Check(!store.Save("Duplicate", {f, f}, &preset, &error) && error.find("same field") != std::string::npos,
        "report a duplicate field instead of a missing applied edit");
    Check(!store.Save("Missing field", {{"weapons", "test", "", 1}}, &preset, &error) && error.find("identity") != std::string::npos,
        "report a missing field identity");
    Check(!store.Save("Non-finite", {{"weapons", "test", "damage.standard_damage", std::numeric_limits<double>::infinity()}},
        &preset, &error) && error.find("finite") != std::string::npos, "report a non-finite field value");
    const Field reference{"throwables", "G-12 High Explosive", "throwable.explosion", 0, "example.mod:cyan_field"};
    Check(store.Save("Named explosion", {reference, f}, &preset, &error) && store.Read(preset.id, &preset) &&
        preset.fields.size() == 2 && preset.fields[0].reference == reference.reference && preset.fields[1].value == 125,
        "Item Presets retains a copied explosion declaration without changing numeric fields");
}

static void TypedItemPresetFixture(const std::wstring& root)
{
    using namespace editorapp::itempresets;
    using namespace customstatus;
    const std::string item = "weapons/typed-preset";
    Store store(root, item, true);
    const Target target{Delivery::Spray, SprayResource{UINT64_C(0xfedcba9876543210)}, 1};
    const Overrides typed{{target, {"example.status:amber", 2.25f, SlotChoice::Custom}}};
    const std::vector<Field> numeric{{"weapons", item, "damage.standard_damage", 50}};
    Preset old, status, read;
    std::string error, bytes;
    Check(store.Save("Stock", numeric, &old, &error) && store.Save("Only status", {}, typed, &status, &error),
        "typed-only and ordinary snapshots both save");
    Check(status.id.rfind("q-", 0) == 0 && store.List().size() == 2 && store.Read(status.id, &read) &&
        read.fields.empty() && read.statuses.size() == 1 && read.statuses.at(target).name == "example.status:amber" &&
        read.statuses.at(target).strength == 2.25f, "typed snapshot preserves exact source and strength");
    Check(!store.Save("ONLY STATUS", numeric, &read, &error) &&
        !store.Save("stock", {}, typed, &read, &error), "both families share one case-insensitive name lock");
    const std::wstring folder = LongPath(root) + L"\\items\\" + ItemSegment(item);
    const std::wstring digits(status.id.begin() + 2, status.id.end());
    const std::wstring live = folder + L"\\q-" + digits + L".json", tombstone = folder + L"\\r-" + digits + L".json";
    Check(hfjson::ReadFile(live, &bytes) && bytes.find("0xfedcba9876543210") != std::string::npos,
        "typed source stays lossless above the JSON exact-number limit");
    Check(!Decode(item, bytes, &read), "typed files cannot be read through the numeric format");
    hfjson::Value doc;
    Check(hfjson::Parse(bytes, &doc, nullptr), "typed snapshot is readable JSON");
    auto& entries = doc.At(STATUS_ROWS).items;
    if (entries.size() == 1) entries.push_back(entries.front());
    Check(!Decode(item, hfjson::Write(doc), &read, true), "duplicate typed slots are rejected instead of silently dropped");
    Check(store.Delete(status.id) && !store.Read(status.id, &read) && hfjson::ReadFile(tombstone, &bytes),
        "typed delete writes an explicit typed tombstone");
    Check(store.Save("Only status", numeric, typed, &status, &error) && store.Read(status.id, &read) &&
        read.fields.size() == 1 && read.statuses.size() == 1, "mixed snapshot can reuse a deleted typed name");
    DeleteFileW(tombstone.c_str());
    const std::wstring active = folder + L"\\" + std::wstring(status.id.begin(), status.id.end()) + L".json";
    DeleteFileW(active.c_str());
    const std::wstring prior = folder + L"\\p-" + std::wstring(old.id.begin(), old.id.end()) + L".json";
    DeleteFileW(prior.c_str());
    DeleteFileW((folder + L"\\write.lock").c_str());
    RemoveDirectoryW(folder.c_str());
}

static void ItemPresetFixture(const std::wstring& root)
{
    using namespace editorapp::itempresets;
    TypedItemPresetFixture(root);
    Store first(root, "weapons/one:..");
    Store other(root, "weapons/two:..");
    Preset saved;
    std::string error;
    const std::vector<Field> fields{{"test", "one", "speed", 11.25}, {"test", "one", "uses", 4294967295.0}};

    Check(first.Save(" ../CON  ", fields, &saved, &error), "item preset saved with a display name that cannot be a path");
    Check(saved.name == "../CON" && saved.fields.size() == 2, "item preset picked a normalized display name and kept listed fields");
    Preset read;
    Check(first.Read(saved.id, &read) && read.name == "../CON" && read.fields.size() == 2 &&
        read.fields[0].value == 11.25 && read.fields[1].value == 4294967295.0, "item preset round-trips without changing values");
    Check(!first.Save("../con", {{"test", "one", "speed", 99}}, &read, &error) && first.Read(saved.id, &read) &&
        read.fields.size() == 2 && read.fields[0].value == 11.25, "a case-equivalent preset cannot overwrite the original");
    Check(other.List().empty() && !other.Read(saved.id, &read) && !other.Delete(saved.id), "another item cannot list, read or delete the first item's id");
    Check(!first.Save("    ", fields, &read, &error) && !first.Save("empty", {}, &read, &error), "empty names and snapshots fail");
    Check(!first.Read("../CON", &read) && !first.Delete("../CON"), "unsafe caller ids cannot become file paths");
    std::wstring folder = LongPath(root) + L"\\items\\" + ItemSegment("weapons/one:..");
    {
        StoreLock lock(folder + L"\\write.lock");
        Check(lock.Ok() && !first.Save("Blocked", fields, &read, &error) && !first.Delete(saved.id) &&
            first.Read(saved.id, &read) && read.fields[0].value == 11.25, "a held writer lock rejects save and delete");
    }
    const std::wstring collision = LongPath(root) + L"\\item-preset-atomic-test";
    std::string bytes;
    Check(WriteNew(collision, "first") && !WriteNew(collision, "second") && hfjson::ReadFile(collision, &bytes) &&
        bytes == "first", "publication cannot replace a destination that already exists");
    DeleteFileW(collision.c_str());
    const std::wstring corrupt = folder + L"\\p-00000000000000000000000000000000.json";
    Check(WriteNew(corrupt, "{broken") && !first.Read("00000000000000000000000000000000", &read) &&
        !first.Save("Cannot check names", fields, &read, &error), "malformed files are not loadable and do not bypass name checks");
    DeleteFileW(corrupt.c_str());
    Check(first.Delete(saved.id) && first.List().empty() && !first.Delete(saved.id), "delete removes exactly one snapshot");
    Check(first.Save("../CON", fields, &read, &error) && read.id != saved.id && !first.Delete(saved.id) &&
        first.Delete(read.id), "a stale id cannot delete a newly saved preset with the same name");
    ItemPresetValidationFixture(root);
    ItemPresetSandboxFixture(root);
    ItemPresetStressFixture(root);
}

namespace
{
using namespace editorapp::itempresets;

std::string StressPresetId(int n)
{
    char id[33];
    snprintf(id, sizeof id, "%032x", (unsigned)n);
    return id;
}

std::string StressPresetName(int n)
{
    char name[32];
    snprintf(name, sizeof name, "Preset %04d", n);
    return name;
}

std::wstring StressPresetPath(const std::wstring& dir, int n)
{
    std::string id = StressPresetId(n);
    return dir + L"\\p-" + std::wstring(id.begin(), id.end()) + L".json";
}

template<class F> double StressPresetMilliseconds(F run)
{
    using namespace std::chrono;
    auto begin = steady_clock::now();
    run();
    return duration<double, std::milli>(steady_clock::now() - begin).count();
}

bool SeedStressItem(const std::wstring& dir, const std::string& item, int count, int marker)
{
    if (!Directory(dir, true)) return false;
    for (int i = 0; i < count; ++i)
        if (!WriteNew(StressPresetPath(dir, i), hfjson::Write(Document(item, StressPresetName(i),
            {{"test", item, "value", double(marker + i)}})))) return false;
    return true;
}

void CheckStressItem(const std::wstring& root, const std::string& item, int count, int marker)
{
    Store store(root, item);
    std::vector<Preset> listed;
    double listMs = StressPresetMilliseconds([&] { listed = store.List(); });
    bool exact = listed.size() == (size_t)count;
    for (int i = 0; exact && i < count; ++i)
    {
        const Preset& p = listed[i];
        exact = p.id == StressPresetId(i) && p.name == StressPresetName(i) &&
            p.fields.size() == 1 && p.fields[0].target == item && p.fields[0].value == marker + i;
    }
    Check(exact, "stress: list is complete, sorted, and limited to the selected item");
    Preset saved, read;
    std::string error;
    const std::vector<Field> fields{{"test", item, "value", double(marker)}};
    bool savedOk = false;
    double saveMs = StressPresetMilliseconds([&] { savedOk = store.Save("New stress preset", fields, &saved, &error); });
    bool readOk = savedOk && Store(root, item).Read(saved.id, &read) &&
        read.fields.size() == 1 && read.fields[0].target == item && read.fields[0].value == marker;
    Check(readOk, "stress: saving and reading through a fresh store round-trips");
    Check(!store.Save("preset 0000", fields, &read, &error), "stress: case-insensitive duplicate cannot replace a preset");
    Check(savedOk && store.Delete(saved.id) && !store.Read(saved.id, &read) &&
        store.List().size() == (size_t)count, "stress: deleting the new preset leaves original presets intact");
    printf("item preset stress: %s, %d presets; list %.2f ms; save %.2f ms\n", item.c_str(), count, listMs, saveMs);
}

bool CheckStressIsolation(const std::wstring& root, const std::string& prefix, int items, int count)
{
    for (int j = 0; j < items; ++j)
    {
        const std::string item = prefix + std::to_string(j);
        Store store(root, item);
        const auto list = store.List();
        if (list.size() != (size_t)count) return false;
        for (int i = 0; i < count; ++i)
            if (list[i].name != StressPresetName(i) || list[i].fields.size() != 1 ||
                list[i].fields[0].target != item || list[i].fields[0].value != j * count + i) return false;
    }
    return true;
}

void RemoveStressItem(const std::wstring& dir, int count)
{
    for (int i = 0; i < count; ++i) DeleteFileW(StressPresetPath(dir, i).c_str());
    DeleteFileW((dir + L"\\write.lock").c_str());
    Check(RemoveDirectoryW(dir.c_str()) != 0, "stress: remove only the disposable fixture directory");
}

void CheckStressGroup(const std::wstring& root, const std::wstring& items, const std::string& prefix, int count, int perItem)
{
    for (int j = 0; j < count; ++j)
    {
        const std::string item = prefix + std::to_string(j);
        Check(SeedStressItem(items + L"\\" + ItemSegment(item), item, perItem, j * perItem), "stress: seed an item");
    }
    for (int j : {0, count / 2, count - 1})
        CheckStressItem(root, prefix + std::to_string(j), perItem, j * perItem);
    bool isolated = false;
    double scanMs = StressPresetMilliseconds([&] { isolated = CheckStressIsolation(root, prefix, count, perItem); });
    Check(isolated, "stress: edits on selected items did not change other items");
    printf("item preset stress: %d items x %d presets; all lists %.2f ms\n", count, perItem, scanMs);
    for (int j = 0; j < count; ++j)
        RemoveStressItem(items + L"\\" + ItemSegment(prefix + std::to_string(j)), perItem);
}

void ItemPresetStressFixture(const std::wstring& presetRoot)
{
    constexpr int Dense = 4096;
    const std::wstring root = LongPath(presetRoot) + L"\\stress";
    const std::wstring items = root + L"\\items";
    const std::string dense = "stress-dense";
    const std::wstring denseDir = items + L"\\" + ItemSegment(dense);
    if (!Directory(root, true) || !Directory(items, true))
    {
        Check(false, "stress: create disposable preset root");
        return;
    }
    Check(SeedStressItem(denseDir, dense, Dense, 0), "stress: seed the dense item");
    CheckStressItem(root, dense, Dense, 0);
    CheckStressGroup(root, items, "stress-item-", 128, 16);
    CheckStressGroup(root, items, "stress-heavy-", 8, 2048);
    RemoveStressItem(denseDir, Dense);
    Check(RemoveDirectoryW(items.c_str()) && RemoveDirectoryW(root.c_str()), "stress: remove generated root");
}
} // namespace
