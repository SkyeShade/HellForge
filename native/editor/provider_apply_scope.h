/* Stock Local Stats and a mod-owned group have different apply and save paths. */
#pragma once
#include <cstddef>
#include <string>

namespace editorapp::provider
{
enum class ShortcutApplyRoute { Stock, Provider, Changed };

inline ShortcutApplyRoute ChooseShortcutApply(bool paintedProvider, bool focusedProvider, bool sameIdentity)
{
    if (!paintedProvider && !focusedProvider) return ShortcutApplyRoute::Stock;
    return sameIdentity ? ShortcutApplyRoute::Provider : ShortcutApplyRoute::Changed;
}

inline std::string ApplyLabel(bool providerGroup, size_t pending, bool modDrafts)
{
    std::string label = providerGroup ? "APPLY MOD GROUP" : modDrafts ? "APPLY STOCK" : "APPLY";
    if (pending) label += "  " + std::to_string(pending);
    return label;
}

inline std::string ModApplyHint(size_t stock)
{
    if (!stock) return "F9 applies only this mod group.";
    return "F9 applies only this mod group. " + std::to_string(stock) +
        (stock == 1 ? " stock edit remains staged." : " stock edits remain staged.");
}
}
