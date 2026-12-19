#pragma once
#include <string_view>

namespace customstatus
{
inline constexpr std::size_t IdentityLimit = 191;
inline constexpr std::size_t TitleLimit = 127;

inline std::size_t QualifiedSeparator(std::string_view name)
{
    if (name.size() > IdentityLimit) return std::string_view::npos;
    auto colon = name.find(':');
    if (colon == std::string_view::npos || colon == 0 || colon + 1 == name.size()) return std::string_view::npos;
    for (std::size_t i = 0; i < name.size(); ++i)
    {
        char c = name[i];
        if (i == colon || (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') || c == '_' || c == '-' || c == '.') continue;
        return std::string_view::npos;
    }
    return colon;
}
}
