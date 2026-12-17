#!/bin/sh
set -eu
here=$(CDPATH='' cd -- "$(dirname -- "$0")" && pwd)
root=$(CDPATH='' cd -- "$here/../../../.." && pwd)
sdk="${1:-$root}"
out=$(mktemp -d)
trap 'rm -rf "$out"' EXIT
python3 "$here/catalog_targets.py" "$sdk" "$out/browse-categories.inc"
c++ -std=c++17 -pedantic-errors -Wall -Wextra -Werror -I "$sdk/native/editor" -I "$out" "$here/catalog_targets.cpp" -o "$out/catalog-targets"
"$out/catalog-targets"
cc -std=c11 -Wall -Wextra -Werror -Wno-return-type -Wno-unused-function -Wno-unused-parameter -Wno-missing-field-initializers \
    -fsanitize=undefined -fno-sanitize-recover=all -I "$sdk" -I "$sdk/native/mod-sdk" \
    "$here/layout_contract.c" -pthread -o "$out/layout-contract"
timeout 12 "$out/layout-contract"
cc -std=c11 -Wall -Wextra -Werror -Wno-return-type -Wno-unused-function -Wno-unused-parameter -Wno-missing-field-initializers \
    -fsanitize=undefined -fno-sanitize-recover=all -I "$sdk" -I "$sdk/native/mod-sdk" \
    -c "$here/fixture.c" -o "$out/fixture.o"
c++ -std=c++17 -pedantic-errors -Wall -Wextra -Werror -D'__declspec(x)=' -fsanitize=undefined -fno-sanitize-recover=all \
    -I "$sdk/native/editor" -I "$sdk/native/mod-sdk" "$here/flow.cpp" "$out/fixture.o" -pthread -o "$out/flow"
timeout 12 "$out/flow"
python3 "$here/extract-entry.py" "$sdk/native/editor" "$out/native-entry.extracted.h"
c++ -std=c++17 -pedantic-errors -Wall -Wextra -Werror -D'__declspec(x)=' -fsanitize=undefined -fno-sanitize-recover=all \
    -I "$sdk/native/editor" -I "$sdk/native/mod-sdk" -I "$out" "$here/startup_swap.cpp" -o "$out/startup-swap"
for scenario in ready late-ready no-event unavailable permanent-refusal source-unloaded apply preset revert host-change older-loader; do
    timeout 12 "$out/startup-swap" "$scenario"
done
cc -std=c11 -Wall -Wextra -Werror -D'__declspec(x)=' -I "$sdk/native/mod-sdk" -I "$out" \
    "$here/startup_swap_loader.c" -o "$out/startup-swap-loader"
for scenario in ready unavailable; do timeout 12 "$out/startup-swap-loader" "$scenario"; done
c++ -std=c++17 -pedantic-errors -Wall -Wextra -Werror -D'__declspec(x)=' -fsanitize=undefined -fno-sanitize-recover=all \
    -I "$sdk/native/editor" -I "$sdk/native/mod-sdk" -I "$out" \
    "$here/native_entry.cpp" "$out/fixture.o" -pthread -o "$out/native-entry"
timeout 12 "$out/native-entry"
python3 "$here/extract-entry.py" "$sdk/native/editor" "$out/native-entry.extracted.h" real-layout
c++ -std=c++17 -pedantic-errors -Wall -Wextra -Werror -DREAL_LAYOUT -D'__declspec(x)=' -fsanitize=undefined -fno-sanitize-recover=all \
    -I "$sdk/native/editor" -I "$sdk/native/mod-sdk" -I "$out" \
    "$here/native_entry.cpp" "$out/fixture.o" -pthread -o "$out/registered-native"
timeout 12 "$out/registered-native"
timeout 12 "$out/registered-native" conflict
timeout 12 "$out/registered-native" catalog-targets
failed=0
for scenario in legacy-footer-reset legacy-reset-unvisited native-revert-unvisited stale-footer-click stale-footer-key native-footer native-footer-input native-footer-reset native-reset-one-page native-reset-both-pages controls ownership mods-item-groups mods-native-links mods-legacy-restore mods-restore mods-ui mods-decimal mods-changes mods-arrows mods-arrow-fallback mods-toggle section-keys nonflat relocation-navigation item-categories category-placement combined-click combined-key combined-invalid combined-stale-input combined-host-lock declared-reset enum-reset combined-retired combined-refused combined-receipt-order combined-unsaved; do
    timeout 12 "$out/registered-native" "$scenario" || failed=1
done
exit "$failed"
