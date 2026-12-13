/* Item Presets list selection, independent of its wheel-controlled scroll offset. */
#pragma once
#include <algorithm>

namespace editorapp
{
inline int StepItemPresetHighlight(int index, int direction, int count)
{
    if (count <= 0) return -1;
    if (index < 0) return direction < 0 ? count - 1 : 0;
    return std::clamp(index + direction, 0, count - 1);
}
}
