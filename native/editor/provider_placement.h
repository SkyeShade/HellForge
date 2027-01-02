/* A provider can target an existing Browse object by its exact identity. */
#pragma once
#include <cstdint>
#include <initializer_list>
#include <string>
#include <string_view>
#include <utility>

namespace editorapp::provider
{
struct WeaponRow { std::string_view category, target; uint64_t resource; bool component; };
struct PageTarget
{
    uint64_t resource;
    std::string category, id;
    PageTarget(uint64_t resource = 0, std::string category = {}, std::string id = {})
        : resource(resource), category(std::move(category)), id(std::move(id)) {}
    bool operator!=(const PageTarget& other) const
    { return resource != other.resource || category != other.category || id != other.id; }
    explicit operator bool() const { return resource || (!category.empty() && !id.empty()); }
};
enum class CategoryPosition { None, First, Last, Before, After };
struct Placement
{
    uint64_t resource;
    std::string section, category, id;
    bool untargeted;
    CategoryPosition position;
    std::string anchor;
    Placement(uint64_t resource = 0, std::string section = {}, std::string category = {}, std::string id = {},
        bool untargeted = false, CategoryPosition position = CategoryPosition::None, std::string anchor = {})
        : resource(resource), section(std::move(section)), category(std::move(category)), id(std::move(id)),
          untargeted(untargeted), position(position), anchor(std::move(anchor)) {}
};

inline bool TargetMatches(const Placement& placement, const PageTarget& page)
{
    if (!placement.category.empty() && !placement.id.empty())
        return !placement.resource && placement.category == page.category && placement.id == page.id;
    return placement.resource && placement.resource == page.resource;
}

template<typename Rows>
inline uint64_t MatchWeaponRows(std::string_view target, const Rows& rows)
{
    uint64_t selected = 0;
    for (const auto& row : rows)
    {
        if (!row.component || row.category != "weapons" || row.target != target || !row.resource) continue;
        if (selected && selected != row.resource) return 0;
        selected = row.resource;
    }
    return selected;
}

template<typename Rows = std::initializer_list<WeaponRow>>
inline uint64_t WeaponPage(std::string_view nav, std::string_view id, const Rows& rows)
{
    constexpr std::string_view prefix = "weapons/";
    if (nav != "primary" && nav != "secondary") return 0;
    if (id.size() <= prefix.size() || id.substr(0, prefix.size()) != prefix) return 0;
    return MatchWeaponRows(id.substr(prefix.size()), rows);
}

inline bool Attached(const Placement& placement, const PageTarget& target, std::string_view page, std::string_view fullSection)
{
    constexpr std::string_view join = "|c|";
    if (!TargetMatches(placement, target) || placement.section.empty() || placement.section.find('|') != std::string_view::npos) return false;
    if (fullSection.size() != page.size() + join.size() + placement.section.size()) return false;
    if (fullSection.substr(0, page.size()) != page) return false;
    fullSection.remove_prefix(page.size());
    return fullSection.substr(0, join.size()) == join && fullSection.substr(join.size()) == placement.section;
}
}
