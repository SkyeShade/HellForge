#include "fixture_assertions.h"
#include "../provider_apply_scope.h"

int main()
{
    using editorapp::provider::ApplyLabel;
    assert(ApplyLabel(0) == "APPLY");
    assert(ApplyLabel(1) == "APPLY  1");
    assert(ApplyLabel(4) == "APPLY  4");
}
