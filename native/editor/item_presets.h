/* The selected item's named presets. The returned ids are opaque and do not change when the list is filtered. */
#pragma once
#include <string>
#include <vector>

namespace catalog { struct Object; }

namespace editorapp
{
struct ItemPresetEntry { std::string id, name; };
std::vector<ItemPresetEntry> ListItemPresets(const catalog::Object* object);
bool SaveItemPreset(const catalog::Object* object, const std::string& name);
bool ApplyItemPreset(const catalog::Object* object, const std::string& id);
bool DeleteItemPreset(const catalog::Object* object, const std::string& id);
std::string AppliedItemPreset(const catalog::Object* object);
void ItemPresetsApplied();
} // namespace editorapp
