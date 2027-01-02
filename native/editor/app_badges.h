#pragma once

#include <string_view>

namespace editorapp
{
inline constexpr bool ShowApplyTiming(std::string_view applies)
{
    return applies != "mission";
}

inline constexpr std::string_view EditedBadge(bool live, bool liveStat, std::string_view applies, bool browse)
{
    return live || liveStat || applies == "mission" || (browse && applies == "debrief") ? "EDITED" : "NEXT BOOT";
}
}
