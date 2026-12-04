#include "../item_preset_navigation.h"
#include <cassert>
using editorapp::StepItemPresetHighlight;
int main()
{
    assert(StepItemPresetHighlight(-1, 1, 0) == -1);
    assert(StepItemPresetHighlight(-1, 1, 7) == 0);
    assert(StepItemPresetHighlight(-1, -1, 7) == 6);
    assert(StepItemPresetHighlight(2, 1, 7) == 3);
    assert(StepItemPresetHighlight(3, -1, 7) == 2);
    assert(StepItemPresetHighlight(0, -1, 7) == 0);
    assert(StepItemPresetHighlight(6, 1, 7) == 6);
}
