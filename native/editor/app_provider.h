/* Provider data shown in F8, never as stock Local Stats rows. */
#pragma once
#include <string>
#include <vector>
#include <optional>
#include <stdint.h>

namespace editorapp
{
namespace provider { struct AuthorLayout; struct ExistingClaim; }
struct Host;
struct Item;
struct Area;
struct ProviderRow
{
    std::string owner, group, field;
    uint64_t generation = 0;
    explicit operator bool() const { return generation != 0; }
    bool operator==(const ProviderRow& other) const
    {
        return owner == other.owner && group == other.group && field == other.field && generation == other.generation;
    }
};
struct ProviderFace
{
    std::string label, base, value, effective, unit, state, detail;
    bool editable = false, editing = false, staged = false;
    std::optional<bool> tick;
};
void InitProviderSettings(const Host& host);
void ProviderSettingsTick(uint64_t now);
void CloseProviderSettings();
bool ProviderSettingsKeys(const std::vector<std::string>& chars, bool ctrl);
ProviderRow FocusedProvider();
void ApplyFocusedShortcut();
void RememberProviderApplyFocus();
bool ProviderDraftsPending();
bool DrawProviderFooter(const Area& at);
void DrawProviderEnumPicker();
std::optional<ProviderFace> ProviderDisplay(const ProviderRow& row);
void StartProviderEdit(const ProviderRow& row);
void DiscardProviderEdit(const ProviderRow& row);
}

#include "catalog.h"
namespace editorapp
{
using catalog::Object;
struct ProviderEntry
{
    const Object* object = nullptr;
    ProviderRow field;
    std::string section, header, label, base, now;
    bool operator==(const ProviderEntry& other) const
    {
        return object == other.object && field == other.field && section == other.section && header == other.header &&
            label == other.label && base == other.base && now == other.now;
    }
};
const std::vector<ProviderEntry>& ProviderEntries();
unsigned ProviderEntryVersion();
void RevealProviderEntry(const ProviderEntry& entry);
void RememberNativeReveal(const catalog::Row* row);
std::string ProviderAuthorHeader(const catalog::Row* row);
int ApplyProviderAuthorLayout(const Object& object, std::vector<Item>& items, std::vector<std::string>* headers = nullptr);
std::optional<double> ProviderNativeValue(const catalog::Row* row, const ProviderRow& provider, uint64_t* revision = nullptr);
bool StageProviderNative(const catalog::Row* row, const ProviderRow& provider, uint64_t revision, double number);
std::vector<Item> WeaponProviderItems(const Object& object, const std::string& section, int depth);
}
