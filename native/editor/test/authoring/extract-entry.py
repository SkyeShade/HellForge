"""Compile the unchanged native parser plus the amended stock and provider input/apply entry points."""
from pathlib import Path
import re
import sys

src = Path(sys.argv[1])
out = Path(sys.argv[2])

def find(file, name):
    code = (src / file).read_text()
    head = re.search(r"^(?:static )?[^\n;]*\b" + name + r"\([^;]*?\)(?: const)?[^\S\n]*\n?[^\S\n]*\{", code, re.M)
    if not head:
        raise ValueError(name)
    start = head.start()
    end = head.end()
    depth = 1
    while depth:
        depth += (code[end] == "{") - (code[end] == "}")
        end += 1
    return code[start:end]

def struct(file, name):
    code = (src / file).read_text()
    head = re.search(r"^struct " + name + r"\b[^;]*?\{", code, re.M)
    if not head:
        raise ValueError(name)
    end = head.end()
    depth = 1
    while depth:
        depth += (code[end] == "{") - (code[end] == "}")
        end += 1
    return code[head.start():end] + ";"

# Keep the same scenarios runnable against the recorded pre-fix sources.
provider_source = (src / "app_provider.cpp").read_text()
if "static PendingNativeReveal nativeReveal;" in provider_source:
    out.with_name("native-reveal-state.extracted.h").write_text(
        struct("app_provider.cpp", "PendingNativeReveal") + "\nstatic PendingNativeReveal nativeReveal;\n")
else:
    out.with_name("native-reveal-state.extracted.h").write_text("")
part_projection = [name for name in ["MovedNativeRows", "EmptiedNativeParts", "TrimMovedPart"]
                   if re.search(r"^static [^\n]*\b" + name + r"\(", provider_source, re.M)]

value_projection = ["DraftOf", "ActiveInput"] if "static const Value* DraftOf(" in provider_source else ["DraftValue"]
edit_commit = ["CloseProviderSettings", "StageProviderValue"] if "static bool CommitProviderInput(" in provider_source else []
apply_input = ["CommitProviderInput"] if edit_commit else []

staging = ["StartScalarInput", "BeginProviderScalar", "BeginEdit", "CodeDirection", "ParseCode", "Parse", "StorageError", "RangeOf", "Valid", "CommitEdit"]
provider = ["AuthorGroupKey", "AuthorLink", "AuthorItem", "HasProviderFields", "AppendAuthored", "OwnedGroup", "CountAuthored", "ReplacedByAuthor", "SetAuthorHeaders", "ApplyProviderAuthorLayout", *value_projection, "ProviderNativeValue", "StageProviderNative", "Numeric", "CanSet", *edit_commit, "StartProviderEdit", *apply_input, "ApplyProvider"]
provider[provider.index("ApplyProviderAuthorLayout"):provider.index("ApplyProviderAuthorLayout")] = part_projection
page = []
markers = []
mods = []
keys = []
if len(sys.argv) > 3:
    for name in ["ClearSupersededPending", "ApplyPendingBatch"]:
        if re.search(r"^[^\n]*\b" + name + r"\([^;]*?\)\s*\{", (src / "app_staging.cpp").read_text(), re.M):
            staging.append(name)
    staging.extend(["Stage", "Apply"])
    provider = ["Weapon", "EditorPage", "AddProviderGroup", "WeaponProviderItems", "AuthorGroups"] + provider + [
        "ProviderEntries", "ProviderEntryVersion", "PublishedGroup", "AppendProviderEntries", "BuildProviderEntries",
        "RefreshProviderEntries", "RevealProviderEntry", "ResolveProviderReveal", "ProviderSettingsTick", "ProviderAuthorHeader",
        "ApplyFocusedShortcut", "Detail", "ProviderDisplay"]
    if "static bool ConfirmPaintedProvider(" in provider_source:
        provider.insert(provider.index("RevealProviderEntry"), "ConfirmPaintedProvider")
    if "static std::optional<AuthoredGroup> ProviderOnlyGroup(" in provider_source:
        provider.insert(provider.index("PublishedGroup"), "ProviderOnlyGroup")
    if "static PendingNativeReveal nativeReveal;" in provider_source:
        index = provider.index("ProviderSettingsTick")
        provider[index:index] = ["RememberNativeReveal", "ResolveNativeReveal"]
    mods = ["ModEntries", "SelectedMod", "ModRows", "ModsProviderOwner", "AddProviderRows", "AddHeldRows", "EntryOf",
            "ScanMods", "ModSummary", "RevealModRow"]
    if "static std::string_view TargetName(" in (src / "app_mods_logs.cpp").read_text():
        mods.insert(mods.index("AddHeldRows"), "TargetName")
    out.with_name("native-mods-types.extracted.h").write_text(
        "\n\n".join(struct("app_internal.h", name) for name in ["ModRow", "ModInfo", "ModEntry"]))
    out.with_name("native-item-type.extracted.h").write_text(struct("app_internal.h", "Item"))
    markers = ["MarkHolders", "Markers", "HolderOf", "RowsMarks"]
    page = ["Hidden", "Toggle", "AddRow", "AddPart", "AddCategory", "ItemsNow", "Items", "FocusRevealedField", "Reveal", "Changes"]
    if "static PendingNativeReveal nativeReveal;" in provider_source:
        page.insert(page.index("Reveal"), "FocusNativeRow")
    keys = ["ChangesKeys", "NextModEntry", "ModsKeys"]
    catalog = ["Category::Count"]
    if "bool IsCopiedProjectile(" in (src / "catalog.cpp").read_text():
        catalog.append("IsCopiedProjectile")
    out.with_name("native-catalog.extracted.h").write_text("\n\n".join(find("catalog.cpp", name) for name in catalog))
out.write_text("\n\n".join([find("app_provider.cpp", name) for name in provider] +
                         [find("app_staging.cpp", name) for name in staging] +
                         [find("app_page.cpp", name) for name in page] +
                         [find("app_staging.cpp", name) for name in markers] +
                         [find("app_mods_logs.cpp", name) for name in mods] +
                         [find("app_keys.cpp", name) for name in keys]))
