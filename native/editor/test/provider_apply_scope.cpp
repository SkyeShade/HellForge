#include "fixture_assertions.h"
#include "../provider_apply_scope.h"

int main()
{
    using namespace editorapp::provider;
    using Choice = ShortcutApplyRoute;
    assert(ChooseShortcutApply(false, false, true) == Choice::Stock); // normal stock shortcut
    assert(ChooseShortcutApply(true, true, true) == Choice::Provider); // same group/row and generation
    assert(ChooseShortcutApply(true, false, false) == Choice::Changed); // retired row must not apply stock
    assert(ChooseShortcutApply(true, true, false) == Choice::Changed); // replacement generation
    assert(ChooseShortcutApply(false, true, false) == Choice::Changed); // newly arrived but unseen mod row
    assert(ApplyLabel(false, 2, false) == "APPLY  2");
    assert(ApplyLabel(false, 2, true) == "APPLY STOCK  2");
    assert(ApplyLabel(true, 2, true) == "APPLY MOD GROUP  2");
    assert(ApplyLabel(true, 0, false) == "APPLY MOD GROUP");
    assert(ModApplyHint(3).find("3 stock edits remain staged") != std::string::npos);
    assert(ModApplyHint(1).find("1 stock edit remains staged") != std::string::npos);
    assert(ModApplyHint(0).find("only this mod group") != std::string::npos);
}
