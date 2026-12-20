/* The editor's window (app_internal.h): HD2R Editor presets, imported and exported, and the PRESETS view. */
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <unordered_map>
#include "app_internal.h"
#include "item_presets.h"
#include "item_preset_store.h"

namespace editorapp
{
/* ---- presets (HD2R Editor's .hd2rpreset.json, in the editor's presets folder) ----
 * A preset is {format "hd2r-editor-preset", version 1, name, editor, runtime, created, fields [{key, value, label}]}:
 * each key is an HD2R Editor row key, which the catalogue gives to the rows on the same bytes (mappings/hd2r-keys.json).
 * Importing stages every field HellForge has a row for (APPLY writes them, DISCARD drops them): projectile swaps
 * first, then the rest, leaving out a weapon's own round while the preset swaps it (as HD2R Editor does). Keys with no
 * row yet (enemies, vehicle zones...) are skipped and counted. Exporting writes the changes saved in Local Stats (and
 * the armor perks the editor keeps) as a preset HD2R Editor reads; SAVE OVER writes them into a preset already there
 * (its name kept), after a second click, as HD2R Editor's SAVE OVER asked "OVERWRITE PRESET?". */
std::vector<PresetFile> g_presets;
int g_preset;
static struct { bool shown = false; std::string name, text; ImU32 colour = TEXT; } g_presetResult;

static std::wstring PresetFolder() { return hfjson::Wide(g_host.modFolder) + L"\\presets"; }
static std::wstring PresetWriteFolder()
{
    std::wstring sandbox = localstats::SandboxFolder();
    return sandbox.empty() ? PresetFolder() : sandbox + L"\\presets";
}

/* Item snapshots hold the native catalogue identities, not shared HD2R import keys. */
using itempresets::Field;
using itempresets::Preset;
using itempresets::Store;
using ItemPresetRows = std::vector<std::pair<const Row*, double>>;
using ItemPresetStatuses = std::vector<std::pair<const Row*, const customstatus::Override*>>;

struct AppliedPreset { Preset snapshot; std::vector<const Row*> statusRows; };
static std::map<std::string, AppliedPreset> g_appliedItemPresets;

static Store ItemPresetStore(const Object* object)
{
    return Store(PresetWriteFolder(), object->id, !localstats::SandboxFolder().empty());
}

/* Resolve the identity on this item's page. The global index can name a different item's row on the same bytes. */
static const Row* ItemPresetRow(const Object* object, const Field& field)
{
    const Row* indexed = g_catalog.Entry(field.category, field.target, field.key);
    if (indexed && indexed->object == object && !IsApLabel(indexed)) return indexed;
    for (const Row* r : object->rows)
        if (!IsApLabel(r) && r->category == field.category && r->target == field.target && r->key == field.key) return r;
    return nullptr;
}

static bool RowsOfItemPreset(const Object* object, const Preset& preset, ItemPresetRows& out, std::string& why)
{
    std::set<const Row*> seen;
    for (const Field& field : preset.fields)
    {
        const Row* row = ItemPresetRow(object, field);
        if (!row) { why = field.key + ": no such field on this item"; return false; }
        if (!seen.insert(row).second) { why = row->label + ": duplicate values for the same field"; return false; }
        for (const Row* sibling : g_catalog.Siblings(row)) seen.insert(sibling);
        double value;
        if (!ResolveExplosionSelection(row, field.value, field.reference, &value))
        { why = row->label + ": saved explosion is unavailable or has no stable identity"; return false; }
        out.emplace_back(row, value);
    }
    return !out.empty() || !preset.statuses.empty();
}

static std::string AppliedItemFieldIssue(const Row* row, double value, bool checkDependencies)
{
    auto error = g_errors.find(row);
    if (error != g_errors.end()) return error->second;
    if (checkDependencies)
    {
        std::string lock = LockOf(row);
        if (lock.empty()) lock = SlotBlock(row);
        if (!lock.empty()) return lock;
    }
    double held;
    if (!Saved(row, &held))
    {
        RowView view = ViewOf(row, false);
        if (!view.has) return "no applied value is available";
        held = view.value;
    }
    return Same(row, held, value) ? "" : "the applied value differs";
}

static std::string ItemPresetMismatch(const ItemPresetRows& rows, bool checkDependencies)
{
    for (const auto& [row, value] : rows)
        if (auto why = AppliedItemFieldIssue(row, value, checkDependencies); !why.empty()) return row->label + ": " + why;
    return {};
}

std::vector<ItemPresetEntry> ListItemPresets(const Object* object)
{
    std::vector<ItemPresetEntry> list;
    if (object) for (auto& p : ItemPresetStore(object).List()) list.push_back({std::move(p.id), std::move(p.name)});
    return list;
}

static std::optional<Field> CaptureItemField(const Row* row, double value)
{
    Field field{row->category, row->target, row->key, value};
    if (!ExplosionSelector(row)) return field;
    field.reference = localstats::Reference(row->category, row->target, row->key);
    double original;
    if (field.reference.empty() && localstats::Get(row->category, row->target, row->key, &original) &&
        !ResolveExplosionSelection(row, original, {}, &field.value))
    {
        Toast(row->label + ": choose the explosion again before saving this preset", ERROR_);
        return {};
    }
    return field;
}

static std::optional<std::vector<Field>> CaptureItemFields(const Object* object)
{
    std::vector<Field> fields;
    std::set<const Row*> seen;
    for (const Row* row : object->rows)
    {
        double value;
        const Row* holder = nullptr;
        if (seen.count(row) || !Saved(row, &value, &holder)) continue;
        /* The AP label has no saved value of its own; the trait slot carries the edit. */
        seen.insert(row);
        for (const Row* sibling : g_catalog.Siblings(row)) seen.insert(sibling);
        const Row* identity = holder && holder->object == object ? holder : row;
        auto field = CaptureItemField(identity, value);
        if (!field) return {};
        fields.push_back(std::move(*field));
    }
    return fields;
}

bool SaveItemPreset(const Object* object, const std::string& name)
{
    if (!object || RefuseLocked()) return false;
    const auto fields = CaptureItemFields(object);
    if (!fields) return false;
    const auto statuses = SavedStatusOverrides(object);
    if (fields->empty() && statuses.empty()) { Toast("This item has no applied edits to save; pending edits need APPLY (F9)", ERROR_); return false; }
    Preset saved;
    std::string error;
    if (!ItemPresetStore(object).Save(name, *fields, statuses, &saved, &error)) { Toast(error, ERROR_); return false; }
    Toast("Saved item preset " + saved.name, OK);
    return true;
}

static bool ValidItemPresetValue(const Row* row, double value, std::string* why)
{
    if (!row->choice.empty() || !row->pick.empty() || row->Valued())
    {
        std::vector<PickEntry> options;
        FillPickerOptions(row, "", options);
        if (std::any_of(options.begin(), options.end(), [&](const PickEntry& p) { return !p.header && p.value == value; })) return true;
        *why = "not an option this field offers";
        return false;
    }
    if (row->unlimited && value == 4294967295.0) return true;
    if (row->code)
    {
        if (Format(row, value) != "?") return true;
        *why = "not an input code";
        return false;
    }
    double valid;
    return Valid(row, value, &valid, why);
}

static int ItemPresetOrder(const std::pair<const Row*, double>& change)
{
    const auto& [row, value] = change;
    if (row->component == "CopiedProjectileLink" || (row->pick == "projectile" && row->fires.empty())) return 0;
    if (row->pick == "explosion") return 1;
    if (row->pick == "status") return catalog::StatusSlotOrder(row->slot ? row->slot : 1, value == 0);
    return 13;
}

static std::string ItemPresetStageLock(const Row* row, double value)
{
    std::string lock = LockOf(row);
    if (lock.empty()) lock = SlotBlock(row);
    if (lock.empty() && row->pick == "status" && value == 0 && LaterSlotFilled(row)) return "empty the later status slots first";
    return lock;
}

/* Stage in a private batch so existing keystrokes are neither mistaken for preset values nor sent by APPLY. */
class ItemPresetBatch
{
    decltype(g_pending) manual;
public:
    ItemPresetBatch() { manual.swap(g_pending); g_markVersion++; }
    ~ItemPresetBatch() { g_pending.swap(manual); g_markVersion++; }

    void Supersede(const Row* row, double value) { ClearSupersededPending(row, value, ViewOf(row, false), manual); }
    void SupersedeStatus(const Row* row) { manual.erase(CustomStatusEffectFor(row)); }
};

static bool PresetStatusRows(const Object* object, const Preset& preset, ItemPresetStatuses& out, std::string& why,
    bool proposed = false)
{
    if (preset.statuses.empty()) return true;
    const auto projected = ItemsForStatusPreset(object, proposed);
    for (const auto& [target, choice] : preset.statuses)
    {
        const Row* row = StatusPresetRow(object, target, projected, proposed);
        if (!row) { why = "The exact status source or slot is not available on this item"; return false; }
        out.emplace_back(row, &choice);
    }
    return true;
}

static std::string PresetStatusMismatch(const ItemPresetStatuses& statuses, bool staged)
{
    for (const auto& [row, choice] : statuses)
    {
        const auto error = g_errors.find(CustomStatusEffectFor(row));
        if (!staged && error != g_errors.end()) return row->label + ": " + error->second;
        if (!StatusPresetMatches(row, *choice, staged)) return row->label + ": could not use its saved status and strength";
    }
    return {};
}

static bool StagePresetNumeric(const std::pair<const Row*, double>& change, std::string& why)
{
    const auto& [row, value] = change;
    why = ItemPresetStageLock(row, value);
    if (why.empty() && ValidItemPresetValue(row, value, &why)) { Stage(row, value); return true; }
    why = row->label + ": " + why;
    return false;
}

static bool StagePresetSlots(ItemPresetRows::const_iterator& next, ItemPresetRows::const_iterator end,
    ItemPresetStatuses& statuses, std::string& why)
{
    auto statusOrder = [](const auto& s) { return PresetStatusOrder(s.first, *s.second); };
    std::stable_sort(statuses.begin(), statuses.end(), [&](const auto& a, const auto& b) { return statusOrder(a) < statusOrder(b); });
    for (const auto& status : statuses)
    {
        while (next != end && ItemPresetOrder(*next) <= statusOrder(status))
            if (!StagePresetNumeric(*next++, why)) return false;
        if (!StagePresetStatus(status.first, *status.second))
        { why = status.first->label + ": its status choice could not be staged"; return false; }
    }
    while (next != end) if (!StagePresetNumeric(*next++, why)) return false;
    return true;
}

static bool PrepareItemPreset(const Object* object, const Preset& preset, ItemPresetRows& rows, std::string& why)
{
    std::stable_sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) { return ItemPresetOrder(a) < ItemPresetOrder(b); });
    auto next = rows.cbegin();
    while (next != rows.cend() && ItemPresetOrder(*next) < 2)
        if (!StagePresetNumeric(*next++, why)) return false;
    ItemPresetStatuses statuses;
    if (!PresetStatusRows(object, preset, statuses, why, true) || !StagePresetSlots(next, rows.cend(), statuses, why)) return false;
    for (const auto& [row, value] : rows)
    {
        RowView view = ViewOf(row);
        if (!view.has || !Same(row, view.value, value)) { why = row->label + ": could not stage its saved value"; return false; }
    }
    why = PresetStatusMismatch(statuses, true);
    return why.empty();
}

bool ApplyItemPreset(const Object* object, const std::string& id)
{
    if (!object || RefuseLocked()) return false;
    Preset p;
    ItemPresetRows rows;
    std::string why;
    if (!ItemPresetStore(object).Read(id, &p)) { Toast("The item preset cannot be read", ERROR_); return false; }
    if (!RowsOfItemPreset(object, p, rows, why)) { Toast(why, ERROR_); return false; }
    ItemPresetBatch batch;
    if (!PrepareItemPreset(object, p, rows, why)) { Toast("Item preset not applied: " + why, ERROR_); return false; }
    const std::string rates = ApplyPendingBatch(true);
    ItemPresetsApplied();
    ItemPresetStatuses statuses;
    if (PresetStatusRows(object, p, statuses, why)) why = PresetStatusMismatch(statuses, false);
    if (why.empty()) why = ItemPresetMismatch(rows, true);
    if (!why.empty()) { Toast("Item preset not fully applied: " + why, ERROR_); return false; }
    for (const auto& [row, value] : rows) batch.Supersede(row, value);
    std::vector<const Row*> statusRows;
    for (const auto& status : statuses)
    {
        batch.SupersedeStatus(status.first);
        statusRows.push_back(status.first);
    }
    Toast(rates.empty() ? "Applied " + p.name : rates, rates.empty() ? OK : PENDING);
    g_appliedItemPresets[object->id] = {std::move(p), std::move(statusRows)};
    return true;
}

static std::string MatchedItemPreset(const Object* object, bool checkDependencies)
{
    if (!object || Locked()) return {};
    auto at = g_appliedItemPresets.find(object->id);
    if (at == g_appliedItemPresets.end()) return {};
    ItemPresetRows rows;
    std::string why;
    ItemPresetStatuses statuses;
    const auto& [saved, statusRows] = at->second;
    size_t i = 0;
    for (const auto& entry : saved.statuses) statuses.emplace_back(statusRows[i++], &entry.second);
    return RowsOfItemPreset(object, saved, rows, why) && ItemPresetMismatch(rows, checkDependencies).empty() &&
        PresetStatusMismatch(statuses, false).empty() ? saved.id : "";
}

std::string AppliedItemPreset(const Object* object) { return MatchedItemPreset(object, false); }

bool DeleteItemPreset(const Object* object, const std::string& id)
{
    if (!object || id.empty() || AppliedItemPreset(object) != id || !ItemPresetStore(object).Delete(id))
    {
        Toast("The applied item preset could not be deleted", ERROR_);
        return false;
    }
    Toast("Deleted item preset " + g_appliedItemPresets[object->id].snapshot.name, OK);
    g_appliedItemPresets.erase(object->id);
    return true;
}

void ItemPresetsApplied()
{
    for (const auto& object : g_catalog.objects)
        if (g_appliedItemPresets.count(object->id) && MatchedItemPreset(object.get(), true).empty()) g_appliedItemPresets.erase(object->id);
}

std::string Narrow(const std::wstring& text)
{
    int n = WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), nullptr, 0, nullptr, nullptr);
    std::string out((size_t)n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.c_str(), (int)text.size(), &out[0], n, nullptr, nullptr);
    return out;
}

/* A preset file's name, editor, runtime and number of fields, or why it cannot be imported (p.error). */
static void ReadPreset(PresetFile& p, const WIN32_FIND_DATAW& found)
{
    std::string text, error;
    hfjson::Value root;
    if (found.nFileSizeHigh || found.nFileSizeLow > (16u << 20)) { p.error = "larger than 16 MB"; return; }
    if (!hfjson::ReadFile(p.path, &text)) { p.error = "cannot be read"; return; }
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF && (unsigned char)text[1] == 0xBB && (unsigned char)text[2] == 0xBF) text.erase(0, 3);
    if (!hfjson::Parse(text, &root, &error)) p.error = "not JSON: " + error;
    else if (root.GetString("format") != "hd2r-editor-preset") p.error = "not an HD2R Editor preset";
    else if (root.GetNumber("version", 0) > 1) p.error = "a newer preset format";
    else
    {
        p.name = root.GetString("name", p.file);
        p.editor = root.GetString("editor");
        p.runtime = root.GetString("runtime");
        const hfjson::Value* fields = root.Find("fields", hfjson::Value::Array);
        p.fields = fields != nullptr ? (int)fields->items.size() : 0;
    }
}

static void ScanPresetFolder(const std::wstring& folder)
{
    WIN32_FIND_DATAW found;
    HANDLE find = FindFirstFileW((folder + L"\\*.json").c_str(), &found);
    if (find == INVALID_HANDLE_VALUE) return;
    do
    {
        PresetFile p;
        p.path = folder + L"\\" + found.cFileName;
        p.file = Narrow(found.cFileName);
        ReadPreset(p, found);
        /* a preset exported this (sandboxed) session replaces the saved one of its name */
        auto same = std::find_if(g_presets.begin(), g_presets.end(), [&](const PresetFile& q) { return q.file == p.file; });
        if (same != g_presets.end()) *same = p; else g_presets.push_back(p);
    } while (FindNextFileW(find, &found));
    FindClose(find);
}

void ScanPresets()
{
    std::wstring folder = PresetFolder(), written = PresetWriteFolder();
    CreateDirectoryW(written.c_str(), nullptr);
    g_presets.clear();
    ScanPresetFolder(folder);
    if (written != folder) ScanPresetFolder(written);
    std::sort(g_presets.begin(), g_presets.end(), [](const PresetFile& a, const PresetFile& b) { return a.file < b.file; });
    g_preset = std::clamp(g_preset, 0, std::max(0, (int)g_presets.size() - 1));
}

/* Reticle styles (WeaponDataComponentData crosshair_type): none (the damage indicator only) and the assault rifle's. */
constexpr double RETICLE_OFF = 3, RETICLE_ON = 4;

/* HD2R's reticle flag over the style number: off is 3 (damage indicator only), on the weapon's own style, or the
 * assault rifle's (4) where the game's own is off */
static bool PresetReticle(const Row* row, const hfjson::Value& v, double* out, std::string* why)
{
    RowView view = ViewOf(row, false);
    double own = view.hasBase ? view.base : view.value;
    return Valid(row, !v.boolean ? RETICLE_OFF : own != RETICLE_OFF && row->OptionOf(own) ? own : RETICLE_ON, out, why);
}

/* a pod slot's pickup ({ref: pickup, id} or "empty") or a name (a mounted weapon's id, a charge weapon whose
 * overcharge explosion it takes): the option it names */
static bool PresetNamed(const Row::Hd2rAs& as, const hfjson::Value& v, double* out, std::string* why)
{
    std::string id = v.kind == hfjson::Value::String ? v.Str() :
        as.kind == "pickup" && v.kind == hfjson::Value::Object && v.GetString("ref") == "pickup" ? v.GetString("id") : "";
    auto found = as.names.find(id);
    if (found == as.names.end()) { *why = id.empty() ? "not a value of this kind" : "'" + id + "' is not one HellForge offers here"; return false; }
    *out = found->second;
    return true;
}

/* A flag (1 or 0), a number, or one of the key's value names as its number, or false with *why. */
static bool NamedValue(const Row::Hd2rAs& as, const hfjson::Value& x, double* n, std::string* why)
{
    if (x.kind == hfjson::Value::Bool) { *n = x.boolean ? 1 : 0; return true; }
    if (x.kind == hfjson::Value::Number) { *n = x.AsNumber(); return true; }
    if (x.kind == hfjson::Value::String)
    {
        auto found = as.names.find(x.Str());
        if (found != as.names.end()) { *n = found->second; return true; }
        *why = "'" + x.Str() + "' is not a value HellForge knows here"; return false;
    }
    *why = "not a value of this kind"; return false;
}

/* A flag, a named value or a slot list's entry as the row's number, or false with *why. */
static bool PresetStructured(const Row* row, const Row::Hd2rAs& as, const hfjson::Value& v, double* out, std::string* why)
{
    if (as.kind == "reticle" && v.kind == hfjson::Value::Bool) return PresetReticle(row, v, out, why);
    if (as.kind == "pickup" || as.kind == "named") return PresetNamed(as, v, out, why);
    double n = 0;
    if (as.kind == "slots")
    {
        if (v.kind != hfjson::Value::Array) { *why = "not a list"; return false; }
        if (as.slot < (int)v.items.size() && !NamedValue(as, v.items[as.slot], &n, why)) return false; /* past the list: an empty slot */
    }
    else if (!NamedValue(as, v, &n, why)) return false;
    return Valid(row, n, out, why);
}

/* A preset's {ref: expect, ...} object. */
static bool IsRef(const hfjson::Value& v, const char* expect) { return v.kind == hfjson::Value::Object && v.GetString("ref") == expect; }

static bool PresetPassive(const Row* row, const hfjson::Value& v, double* out, std::string* why)
{
    if (v.kind == hfjson::Value::String && (v.Str() == "kit" || v.Str() == "none")) { *out = -1; return true; }
    if (v.kind == hfjson::Value::Number && row->OptionOf(v.AsNumber())) { *out = v.AsNumber(); return true; }
    *why = "not a passive HellForge can give"; return false;
}

static bool PresetStatus(const hfjson::Value& v, double* out, std::string* why)
{
    if (v.kind != hfjson::Value::String) { *why = "not a status id"; return false; }
    if (v.Str() == "none") { *out = 0; return true; }
    auto s = g_catalog.hd2rStatuses.find(v.Str());
    if (s == g_catalog.hd2rStatuses.end() || !g_catalog.Reference("status", s->second)) { *why = "status " + v.Str() + " is not one a damage type can apply"; return false; }
    *out = s->second; return true;
}

static bool PresetExplosion(const Row* row, const hfjson::Value& v, double* out, std::string* why)
{
    if (IsRef(v, "none")) { *out = 0; return true; }
    auto e = IsRef(v, "explosion") ? g_catalog.hd2rExplosions.find(v.GetString("id")) : g_catalog.hd2rExplosions.end();
    if (e == g_catalog.hd2rExplosions.end()) { *why = "not a catalogued explosion"; return false; }
    if (std::find(row->exclude.begin(), row->exclude.end(), e->second) != row->exclude.end()) { *why = "an explosion this slot does not offer"; return false; }
    *out = e->second; return true;
}

static bool PresetProjectile(const hfjson::Value& v, double* out, std::string* why)
{
    auto o = IsRef(v, "output") ? g_catalog.hd2rOutputs.find(v.GetString("id")) : g_catalog.hd2rOutputs.end();
    if (o == g_catalog.hd2rOutputs.end()) { *why = "not a projectile donor HellForge knows"; return false; }
    *out = o->second; return true;
}

/* A preset's stored value as the row's number (Local Stats's and the picker's), or false with *why. */
static bool PresetValue(const Row* row, const std::string& key, const hfjson::Value& v, double* out, std::string* why)
{
    if (auto as = row->hd2rAs.find(key); as != row->hd2rAs.end()) return PresetStructured(row, as->second, v, out, why);
    const std::string& kind = row->hd2rKind;
    if (kind == "passive") return PresetPassive(row, v, out, why);
    if (kind == "status") return PresetStatus(v, out, why);
    if (kind == "explosion") return PresetExplosion(row, v, out, why);
    if (kind == "projectile") return PresetProjectile(v, out, why);
    if (kind == "uses" && v.kind == hfjson::Value::String && v.Str() == "unlimited")
    {
        if (!row->unlimited) { *why = "unlimited uses are not offered here"; return false; }
        *out = 4294967295.0; return true;
    }
    if (v.kind != hfjson::Value::Number) { *why = "not a number"; return false; }
    return Valid(row, v.AsNumber(), out, why);
}

/* A preset's fields by key (a key twice: the last value, as HD2R Editor does), into the file read into root; false
 * (said in a toast) when there are none to read. */
static bool PresetFields(const PresetFile& p, hfjson::Value* root, std::map<std::string, const hfjson::Value*>* byKey)
{
    std::string text, error;
    if (!p.error.empty() || !hfjson::ReadFile(p.path, &text)) { Toast("The preset cannot be read", ERROR_); return false; }
    if (text.size() >= 3 && (unsigned char)text[0] == 0xEF) text.erase(0, 3);
    if (!hfjson::Parse(text, root, &error)) { Toast("The preset is not JSON: " + error, ERROR_); return false; }
    const hfjson::Value* fields = root->Find("fields");
    if (fields == nullptr || fields->kind != hfjson::Value::Array) { Toast("The preset has no fields", ERROR_); return false; }
    for (const hfjson::Value& f : fields->items)
        if (f.kind == hfjson::Value::Object && !f.GetString("key").empty()) if (const hfjson::Value* v = f.Find("value")) (*byKey)[f.GetString("key")] = v;
    return true;
}

/* A field HD2R Editor has no key for (an enemy family swap, a patrol or straggler setting, #663) goes into a preset under
 * HellForge's own key, "hf|category|target|key": HD2R Editor skips it, HellForge reads it back. */
static const char OWN_KEY[] = "hf|";
static std::string OwnPresetKey(const Row* row) { return OWN_KEY + row->category + "|" + row->target + "|" + row->key; }
static std::unordered_map<std::string, const Row*> g_ownKeyRows; /* filled for one import */

/* What an import did: values staged, left out (for a weapon's own round while the preset swaps it), refused (the first
 * refusal's reason) and skipped (keys with no row yet, by family), and the rows staged. */
struct ImportCount { int staged = 0, locked = 0, refused = 0; std::map<std::string, int> skipped; std::string firstWhy; std::set<const Row*> done; };

/* The preset's value for one of its key's rows; counted: the key's value was counted already (a slot list stages several
 * rows: one value of the preset). */
static void ImportRow(const Row* row, const std::string& key, const hfjson::Value& stored, int pass, ImportCount& count, bool& counted)
{
    double value;
    std::string why;
    if (!PresetValue(row, key, stored, &value, &why))
    {
        if (!counted) count.refused++;
        counted = true;
        if (count.firstWhy.empty()) count.firstWhy = row->object->name + SEP + row->label + ": " + why;
        return;
    }
    if (pass == 1 && !LockOf(row).empty()) { if (!counted) count.locked++; counted = true; return; }
    count.done.insert(row);
    Stage(row, value);
    if (!counted) count.staged++;
    counted = true;
}

/* A preset key's value onto its rows, those of this pass (0 the projectile swaps, 1 the rest). */
/* A HellForge key's value onto its row (OwnPresetKey). */
static void ImportOwnKey(const std::string& key, const hfjson::Value& stored, int pass, ImportCount& count)
{
    auto own = g_ownKeyRows.find(key);
    if (own == g_ownKeyRows.end()) { if (pass == 0) count.skipped["hf"]++; return; }
    const Row* row = own->second;
    bool counted = false;
    if ((row->hd2rKind == "projectile" && row->fires.empty()) == (pass == 0) && !count.done.count(row)) ImportRow(row, key, stored, pass, count, counted);
}

static void IndexOwnKeys()
{
    g_ownKeyRows.clear();
    for (const Row& row : g_catalog.rows)
        if (row.hd2r.empty() && !row.RetiredCopy()) g_ownKeyRows.emplace(OwnPresetKey(&row), &row);
}

static void ImportKey(const std::string& key, const hfjson::Value& stored, int pass, ImportCount& count)
{
    if (key.compare(0, sizeof OWN_KEY - 1, OWN_KEY) == 0) { ImportOwnKey(key, stored, pass, count); return; }
    auto range = g_catalog.byHd2r.equal_range(key);
    if (range.first == range.second)
    {
        if (pass == 0) count.skipped[key.substr(0, key.find('|'))]++;
        return;
    }
    bool counted = false; /* a slot list stages several rows: one value of the preset */
    bool plain = false;   /* a number's key: its first row only (the page it belongs to, not a shared one) */
    for (auto it = range.first; it != range.second; ++it)
    {
        const Row* row = it->second;
        if (!row->hd2rAs.count(key)) { if (plain) continue; plain = true; }
        if ((row->hd2rKind == "projectile" && row->fires.empty()) != (pass == 0) || count.done.count(row)) continue;
        ImportRow(row, key, stored, pass, count, counted);
    }
}

/* The keys skipped (no HellForge row yet), by family ("enemies 12, vehicles 3"); *skip how many. */
static std::string SkippedFamilies(const std::map<std::string, int>& skipped, int* skip)
{
    static const std::map<std::string, std::string> names = {{"en", "enemies"}, {"ve", "vehicles"}, {"mi", "missions"}, {"mo", "missions"},
        {"mt", "missions"}, {"hd", "Helldiver"}, {"pw", "weapons"}, {"sp", "support weapons"}, {"st", "stratagems"}, {"th", "throwables"},
        {"sb", "backpacks"}, {"bo", "boosters"}, {"ex", "explosions"}, {"me", "melee"}, {"rs", "resupply"}, {"ap", "armor perks"},
        {"se", "status effects"}, {"ar", "armor"}, {"ed", "spawning"}, {"dm", "destruction"}, {"eo", "spawning"}, {"hf", "HellForge fields"}};
    std::string families;
    *skip = 0;
    for (auto& s : skipped)
    {
        auto name = names.find(s.first);
        *skip += s.second;
        families += (families.empty() ? "" : ", ") + (name != names.end() ? name->second : s.first) + " " + std::to_string(s.second);
    }
    return families;
}

void ImportPreset(const PresetFile& p)
{
    if (RefuseLocked()) return;
    hfjson::Value root;
    std::map<std::string, const hfjson::Value*> byKey;
    if (!PresetFields(p, &root, &byKey)) return;
    ImportCount count;
    IndexOwnKeys();
    for (int pass = 0; pass < 2; pass++) /* the projectile swaps first: they decide which round's rows apply */
        for (auto& e : byKey) ImportKey(e.first, *e.second, pass, count);
    int skip;
    std::string families = SkippedFamilies(count.skipped, &skip);
    g_presetResult.shown = true;
    g_presetResult.name = root.GetString("name", p.file);
    g_presetResult.text = std::to_string(count.staged) + " staged (APPLY writes them)" +
        (skip ? ", " + std::to_string(skip) + " with no HellForge row yet (" + families + ")" : "") +
        (count.locked ? ", " + std::to_string(count.locked) + " for a weapon's own round while the preset swaps it" : "") +
        (count.refused ? ", " + std::to_string(count.refused) + " refused (" + count.firstWhy + (count.refused > 1 ? ", ..." : "") + ")" : "");
    g_presetResult.colour = count.staged ? OK : PENDING;
    g_host.api->log(g_host.mod, "editor: preset %s: %s", g_presetResult.name.c_str(), g_presetResult.text.c_str());
    Sound(count.staged ? sounds::APPLY : sounds::ERROR_);
    Toast(std::to_string(count.staged) + " preset value" + (count.staged == 1 ? "" : "s") + " staged from " + g_presetResult.name, count.staged ? OK : PENDING);
}

/* A value's name among the key's names, else its number. */
static hfjson::Value ValueName(const Row::Hd2rAs& as, double n)
{
    for (auto& [k, v] : as.names) if (v == n) return hfjson::Value::MakeString(k);
    return hfjson::Value::MakeNumber(n, n == floor(n));
}

/* A pod slot's pickup ({ref: pickup, id}, or "empty") or a name, for the value; null when it names none. */
static hfjson::Value EncodeNamed(const Row::Hd2rAs& as, double value)
{
    for (auto& [k, v] : as.names)
    {
        if (v != value) continue;
        if (as.kind == "named" || k == "empty") return hfjson::Value::MakeString(k);
        hfjson::Value pickup;
        pickup.kind = hfjson::Value::Object;
        pickup.members.emplace_back("ref", hfjson::Value::MakeString("pickup"));
        pickup.members.emplace_back("id", hfjson::Value::MakeString(k));
        return pickup;
    }
    return hfjson::Value();
}

/* A slot list: every slot's value, in order. */
static hfjson::Value EncodeSlots(const std::string& key, const Row::Hd2rAs& as, const std::map<const Row*, double>& values)
{
    hfjson::Value list;
    list.kind = hfjson::Value::Array;
    std::vector<std::pair<int, double>> slots;
    for (auto& [row, v] : values) slots.push_back({row->hd2rAs.at(key).slot, v});
    std::sort(slots.begin(), slots.end());
    bool rates = as.names.empty(); /* fire rates: all three, 0 an empty slot */
    if (!rates) while (!slots.empty() && slots.back().second == 0) slots.pop_back();
    for (auto& [slot, v] : slots) if (rates || v != 0) list.items.push_back(rates ? hfjson::Value::MakeNumber(v, false) : ValueName(as, v));
    return list;
}

/* A structured key's value as a preset stores it, from its rows' values (a slot list: every slot's, in order). */
static hfjson::Value PresetEncodeStructured(const std::string& key, const Row::Hd2rAs& as, const std::map<const Row*, double>& values)
{
    hfjson::Value list;
    if (values.empty()) return list;
    if (as.kind == "bool") return hfjson::Value::MakeBool(values.begin()->second != 0);
    if (as.kind == "reticle") return hfjson::Value::MakeBool(values.begin()->second != RETICLE_OFF);
    if (as.kind == "enum") return hfjson::Value::MakeNumber(values.begin()->second, true);
    if (as.kind == "pickup" || as.kind == "named") return EncodeNamed(as, values.begin()->second);
    if (as.kind != "slots") return list; /* "ap": the traits carry its bytes */
    return EncodeSlots(key, as, values);
}

/* A preset's {ref, id} object ({ref} alone without an id). */
static hfjson::Value RefObject(const char* ref, const std::string* id)
{
    hfjson::Value out;
    out.kind = hfjson::Value::Object;
    out.members.emplace_back("ref", hfjson::Value::MakeString(ref));
    if (id) out.members.emplace_back("id", hfjson::Value::MakeString(*id));
    return out;
}

static hfjson::Value EncodeStatus(double v)
{
    if (v == 0) return hfjson::Value::MakeString("none");
    auto s = g_catalog.statusOf.find(v);
    return s != g_catalog.statusOf.end() ? hfjson::Value::MakeString(s->second) : hfjson::Value();
}

static hfjson::Value EncodeExplosion(double v)
{
    if (v == 0) return RefObject("none", nullptr);
    auto e = g_catalog.explosionOf.find(v);
    return e != g_catalog.explosionOf.end() ? RefObject("explosion", &e->second) : hfjson::Value();
}

static hfjson::Value EncodeProjectile(double v)
{
    auto o = g_catalog.outputOf.find(v);
    return o != g_catalog.outputOf.end() ? RefObject("output", &o->second) : hfjson::Value();
}

/* A row's value as a preset stores it, or a null value when it has none HD2R Editor would read. */
static hfjson::Value PresetEncode(const Row* row, double v)
{
    const std::string& kind = row->hd2rKind;
    if (kind == "passive") { if (v < 0) return hfjson::Value::MakeString("kit"); return hfjson::Value::MakeNumber(v, true); }
    if (kind == "status") return EncodeStatus(v);
    if (kind == "explosion") return EncodeExplosion(v);
    if (kind == "projectile") return EncodeProjectile(v);
    if (row->unlimited && v == 4294967295.0) return hfjson::Value::MakeString("unlimited");
    return hfjson::Value::MakeNumber(v, row->Whole());
}

/* A structured key's rows and their values: saved, else as shown. */
static std::map<const Row*, double> KeyValues(const std::string& key)
{
    std::map<const Row*, double> values;
    auto range = g_catalog.byHd2r.equal_range(key);
    for (auto it = range.first; it != range.second; ++it)
    {
        double s;
        if (Saved(it->second, &s)) values[it->second] = s;
        else if (RowView view = ViewOf(it->second, false); view.has) values[it->second] = view.value;
    }
    return values;
}

/* The saved changes by preset key (a key once, from its first row), and the structured keys' values from all their rows. */
static void CollectFields(std::map<std::string, std::pair<const Row*, double>>& fields, std::map<std::string, hfjson::Value>& structured)
{
    for (const Row* row : SavedRows())
    {
        double v;
        if (!Saved(row, &v)) continue;
        if (row->hd2r.empty()) { fields.emplace(OwnPresetKey(row), std::make_pair(row, v)); continue; }
        auto as = row->hd2rAs.find(row->hd2r[0]);
        if (as == row->hd2rAs.end()) { fields.emplace(row->hd2r[0], std::make_pair(row, v)); continue; }
        if (structured.count(row->hd2r[0])) continue;
        hfjson::Value value = PresetEncodeStructured(row->hd2r[0], as->second, KeyValues(row->hd2r[0]));
        if (!value.IsNull()) structured[row->hd2r[0]] = value;
        fields.emplace(row->hd2r[0], std::make_pair(row, v));
    }
}

/* The preset's fields list ({key, value, label}), of the keys whose value HD2R Editor would read; *written how many. */
static hfjson::Value FieldList(const std::map<std::string, std::pair<const Row*, double>>& fields, const std::map<std::string, hfjson::Value>& structured,
    int* written)
{
    hfjson::Value list;
    list.kind = hfjson::Value::Array;
    for (auto& f : fields)
    {
        auto s = structured.find(f.first);
        hfjson::Value value = s != structured.end() ? s->second : PresetEncode(f.second.first, f.second.second);
        if (value.IsNull()) continue;
        hfjson::Value field;
        field.kind = hfjson::Value::Object;
        field.members.emplace_back("key", hfjson::Value::MakeString(f.first));
        field.members.emplace_back("value", value);
        field.members.emplace_back("label", hfjson::Value::MakeString(f.second.first->object->name + SEP + f.second.first->label));
        list.items.push_back(field);
        (*written)++;
    }
    return list;
}

/* The saved changes written as a preset named name at path, then the list read again with it selected: how many
 * fields, or -1 (toasted) when there is nothing to write or it could not be written. */
static int WritePreset(const std::wstring& path, const std::string& name)
{
    std::map<std::string, std::pair<const Row*, double>> fields;
    std::map<std::string, hfjson::Value> structured; /* flags, named values, slot lists: from every slot's row */
    CollectFields(fields, structured);
    if (fields.empty()) { Toast("Nothing to save: no change is saved yet", PENDING); return -1; }
    SYSTEMTIME now;
    GetSystemTime(&now);
    char created[32];
    snprintf(created, sizeof created, "%04d-%02d-%02dT%02d:%02d:%02dZ", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    hfjson::Value root;
    root.kind = hfjson::Value::Object;
    int written = 0;
    hfjson::Value list = FieldList(fields, structured, &written);
    root.members.emplace_back("format", hfjson::Value::MakeString("hd2r-editor-preset"));
    root.members.emplace_back("version", hfjson::Value::MakeNumber(1, true));
    root.members.emplace_back("name", hfjson::Value::MakeString(name.substr(0, 40)));
    root.members.emplace_back("editor", hfjson::Value::MakeString("HellForge"));
    root.members.emplace_back("runtime", hfjson::Value::MakeString(g_catalog.hd2rRuntime));
    root.members.emplace_back("created", hfjson::Value::MakeString(created));
    root.members.emplace_back("fields", list);
    CreateDirectoryW(PresetWriteFolder().c_str(), nullptr);
    if (!hfjson::WriteAtomically(path, hfjson::Write(root))) { Toast("The preset could not be written", ERROR_); return -1; }
    ScanPresets();
    for (int i = 0; i < (int)g_presets.size(); i++) if (g_presets[i].path == path) g_preset = i;
    Sound(sounds::APPLY);
    return written;
}

static std::string Changes(int n) { return std::to_string(n) + " saved change" + (n == 1 ? "" : "s"); }

static void ExportPreset()
{
    SYSTEMTIME now;
    GetSystemTime(&now);
    char stamp[32];
    snprintf(stamp, sizeof stamp, "%04d-%02d-%02d %02d%02d%02d", now.wYear, now.wMonth, now.wDay, now.wHour, now.wMinute, now.wSecond);
    std::string name = std::string("HellForge ") + stamp;
    int written = WritePreset(PresetWriteFolder() + L"\\" + hfjson::Wide(name) + L".hd2rpreset.json", name);
    if (written >= 0) Toast(Changes(written) + " exported as " + name, OK);
}

/* SAVE OVER: the first click arms the row's button for a few seconds, the second writes the saved changes into that
 * preset's file under its own name (a sandboxed session writes its copy, which the list then shows, as EXPORT does). */
static struct { int row = -1; float until = 0; } g_saveOver;

static void SaveOverPreset(int i)
{
    const PresetFile& p = g_presets[i];
    if (g_saveOver.row != i || g_time > g_saveOver.until)
    {
        g_saveOver = {i, g_time + 4.0f};
        Sound(sounds::CLICK);
        return;
    }
    g_saveOver.row = -1;
    std::string name = p.name.substr(0, 40);
    int written = WritePreset(PresetWriteFolder() + L"\\" + hfjson::Wide(p.file), name);
    if (written >= 0) Toast(Changes(written) + " saved over " + name, OK);
}

static void OpenPresetFolder()
{
    std::wstring folder = PresetFolder();
    CreateDirectoryW(folder.c_str(), nullptr);
    std::wstring command = L"explorer.exe \"" + folder + L"\"";
    STARTUPINFOW si = {sizeof si};
    PROCESS_INFORMATION pi;
    if (CreateProcessW(nullptr, &command[0], nullptr, nullptr, FALSE, 0, nullptr, nullptr, &si, &pi)) { CloseHandle(pi.hThread); CloseHandle(pi.hProcess); }
    /* a session's game may not start other programs (its job holds it alone): the folder is said instead */
    else Toast("The presets are in " + Narrow(folder), PENDING);
}

void DrawPresets(float y0, float h)
{
    float W = PANEL_W;
    g_cv.Rect(0, y0, W, h, PANEL, 1);
    g_cv.Text("PRESETS", 20, y0 + 24, T(20, TEXT, ui::TITLE));
    g_cv.Text("HD2R Editor presets (.hd2rpreset.json). IMPORT stages one for APPLY; SAVE OVER replaces it with your changes.",
        20, y0 + 47, T(SZ_SMALL, FAINT, ui::BODY, ui::LEFT, W - 520));
    float bx = W - 20;
    bx -= 150; if (Button("EXPORT", {bx, y0 + 16, 150, 34}, NORMAL, ui::Id("presetexport"))) ExportPreset();
    bx -= 160; if (Button("OPEN FOLDER", {bx, y0 + 16, 150, 34}, NORMAL, ui::Id("presetfolder"))) OpenPresetFolder();
    bx -= 130; if (Button("REFRESH", {bx, y0 + 16, 120, 34}, NORMAL, ui::Id("presetscan"))) ScanPresets();
    float hy = y0 + 66;
    if (g_presetResult.shown)
    {
        g_cv.Text(g_presetResult.name + ":  " + Translated(g_presetResult.text), 20, hy + 12, Raw(T(SZ_SMALL, g_presetResult.colour, ui::BODY, ui::LEFT, W - 40)));
        hy += 26;
    }
    g_cv.Rect(0, hy, W, 22, HEADER, 2);
    g_cv.Text("PRESET", 20, hy + 11, T(SZ_TINY, FAINT, ui::TITLE));
    g_cv.Text("FILE", 420, hy + 11, T(SZ_TINY, FAINT, ui::TITLE));
    g_cv.Text("FIELDS", W - 452, hy + 11, T(SZ_TINY, FAINT, ui::TITLE, ui::RIGHT));
    g_cv.Text("MADE WITH", W - 262, hy + 11, T(SZ_TINY, FAINT, ui::TITLE, ui::RIGHT));
    if (g_presets.empty())
        g_cv.Text("No presets yet. OPEN FOLDER and put .hd2rpreset.json files there, or EXPORT your saved changes.", 20, hy + 44, T(SZ_SMALL, FAINT));
    ListOpts o;
    o.x = 0; o.y = hy + 24; o.w = W; o.h = y0 + h - hy - 28; o.rowH = 36; o.count = (int)g_presets.size(); o.selected = g_preset; o.key = "presets"; o.focused = true;
    o.click = [&](int i) { if (g_preset == i && g_presets[i].error.empty()) ImportPreset(g_presets[i]); else g_preset = i; };
    o.draw = [&](int i, float x, float y, float lw, float rh, bool hovered) {
        const PresetFile& p = g_presets[i];
        bool selected = i == g_preset;
        if (selected) { g_cv.Rect(x + 8, y + 2, lw - 16, rh - 4, SELECT, 2); g_cv.Rect(x + 8, y + 2, 3, rh - 4, GOLD, 3); }
        else if (hovered) g_cv.Rect(x + 8, y + 2, lw - 16, rh - 4, HOVER, 2);
        float cy = y + rh / 2;
        g_cv.Text(p.error.empty() ? p.name : p.file, x + 20, cy, Raw(T(SZ_LABEL, p.error.empty() ? (selected ? TEXT : DIM) : FAINT, ui::BODY, ui::LEFT, 380)));
        TextOpts second = T(SZ_SMALL, p.error.empty() ? FAINT : ERROR_, ui::BODY, ui::LEFT, lw - 420 - 610);
        second.shown = p.error.empty();
        g_cv.Text(p.error.empty() ? p.file : p.error, x + 420, cy, second);
        if (p.error.empty())
        {
            g_cv.Text(std::to_string(p.fields), x + lw - 452, cy, T(SZ_SMALL, DIM, ui::BODY, ui::RIGHT, 80));
            g_cv.Text(p.editor.empty() ? "?" : p.editor + (p.runtime.empty() ? "" : "  (" + p.runtime + ")"), x + lw - 262, cy, Raw(T(SZ_TINY, FAINT, ui::BODY, ui::RIGHT, 170)));
        }
    };
    o.after = [&](int i, float x, float y, float lw, float rh) {
        if (!g_presets[i].error.empty()) return;
        if (Button("IMPORT", {x + lw - 116, y + 4, 100, rh - 8}, PRIMARY, ui::Id("presetimport", (uint64_t)i)))
        { g_preset = i; ImportPreset(g_presets[i]); }
        bool armed = g_saveOver.row == i && g_time <= g_saveOver.until;
        if (Button(armed ? "CONFIRM?" : "SAVE OVER", {x + lw - 246, y + 4, 120, rh - 8}, armed ? DANGER : NORMAL, ui::Id("presetover", (uint64_t)i)))
        { g_preset = i; SaveOverPreset(i); }
    };
    List(o);
}
} // namespace editorapp
