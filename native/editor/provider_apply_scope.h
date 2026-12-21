/* One Apply control counts all staged stock and provider edits. */
#pragma once
#include <cstddef>
#include <string>

namespace editorapp::provider
{
inline std::string ApplyLabel(size_t pending)
{
    return pending ? "APPLY  " + std::to_string(pending) : "APPLY";
}
}
