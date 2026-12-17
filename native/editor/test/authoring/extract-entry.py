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
provider = ["AuthorGroupKey", "AuthorLink", "AuthorItem", "HasProviderFields", "AppendAuthorGroup", "AppendAuthored", "AppendPositioned", "InsertPositioned", "OwnedGroup", "CountAuthored", "ReplacedByAuthor", "SetAuthorHeaders", "ApplyProviderAuthorLayout", *value_projection, "ProviderNativeValue", "StageProviderNative", "Numeric", "CanSet", *edit_commit, "StartProviderEdit", *apply_input, "ApplyProvider"]
provider[provider.index("ApplyProviderAuthorLayout"):provider.index("ApplyProviderAuthorLayout")] = part_projection
page = []
markers = []
mods = []
keys = []
footer = []
views = []
if len(sys.argv) > 3:
    for name in ["ClearSupersededPending", "WritePendingRows", "FinishPendingBatch", "ApplyPendingBatch", "ToastCombinedApply"]:
        if re.search(r"^[^\n]*\b" + name + r"\([^;]*?\)\s*\{", (src / "app_staging.cpp").read_text(), re.M):
            staging.append(name)
    staging.extend(["Stage", "StageReset", "Apply", "Discard", "StageResetAll"])
    if re.search(r"^bool CanResetAll\(", (src / "app_staging.cpp").read_text(), re.M):
        staging.insert(staging.index("StageResetAll"), "CanResetAll")
    footer = ["FooterHint", "DrawFooter"]
    provider = ["Weapon", "ExactPageObject", "EditorPage", "AddProviderGroup", "WeaponProviderItems", "AuthorGroups"] + provider + [
        "ProviderEntries", "ProviderEntryVersion", "PublishedGroup", "AppendProviderEntries", "BuildProviderEntries",
        "RefreshProviderEntries", "RevealProviderEntry", "ProviderDestination", "ResolveProviderReveal", "ShowProviderApplyIssues", "ProviderSettingsTick", "ProviderAuthorHeader",
        "ResetProviderField", "RestoreProviderDefault", "TypeInput", "StageChoice", "EnumKeys",
        "CloseStaleProviderInput", "NumberKeys", "EditKeys", "ProviderSettingsKeys", "ProviderDraftCount", "FinishApplyInput", "QueueProviderEdits", "ApplyFocusedShortcut", "Detail", "ProviderDisplay"]
    if "void RevertProviderEdit(" in provider_source:
        footer_state = "static bool providerResets;\nstatic std::vector<ProviderRow> resetRows;\nstatic void RefreshProviderResets();\n"
        if "static void RememberLegacyResetRows(" in provider_source:
            footer_state += ("static std::map<uint64_t, std::vector<ProviderEntry>> legacyResetRows;\n"
                             "static std::optional<Identity> staleInputIdentity;\nstatic unsigned staleInputFrame;\n")
            provider.insert(provider.index("WeaponProviderItems"), "RememberLegacyResetRows")
        out.with_name("provider-footer-state.extracted.h").write_text(footer_state)
        index = provider.index("TypeInput")
        provider[index:index] = ["RevertProviderEdit", "HasProviderDrafts", "DiscardProviderEdits",
                                *(["ResetProviderRows"] if "static int ResetProviderRows(" in provider_source else []),
                                "RefreshProviderResets", "HasProviderResets", "StageProviderResets"]
        index = provider.index("EditKeys")
        provider[index:index] = ["ProviderNumberOpen", "CommitProviderClick"]
    else:
        out.with_name("provider-footer-state.extracted.h").write_text("")
        provider.insert(provider.index("ResetProviderField"), "DiscardProviderEdit")
    if "static void ApplyInputKeys(" in provider_source:
        provider.insert(provider.index("EditKeys"), "ApplyInputKeys")
    if "bool DrawProviderFooter(" in provider_source:
        provider.extend(["FocusedNativeItem", "ProviderButton", "DrawProviderFooter"])
    if "static bool ConfirmPaintedProvider(" in provider_source:
        provider.insert(provider.index("RevealProviderEntry"), "ConfirmPaintedProvider")
    if "static void AppendLegacyModEntries(" in provider_source:
        i = provider.index("BuildProviderEntries")
        provider[i:i] = ["LegacyModTarget", "AppendLegacyModEntries", "LegacyModEntries"]
        with out.with_name("provider-footer-state.extracted.h").open("a") as state:
            state.write("static std::vector<ProviderEntry> legacyModEntries;\n"
                        "using ProviderTargets = std::map<std::pair<std::string, std::string>, const Object*>;\n")
    if "static std::optional<AuthoredGroup> ProviderOnlyGroup(" in provider_source:
        provider.insert(provider.index("PublishedGroup"), "ProviderOnlyGroup")
    if "static PendingNativeReveal nativeReveal;" in provider_source:
        index = provider.index("ProviderSettingsTick")
        provider[index:index] = ["RememberNativeReveal", "ResolveNativeReveal"]
    provider.extend(["NudgeProvider", "DraftEntry", "AppendProviderChanges", "UndoProviderChange"])
    mods = ["ModEntries", "SelectedMod", "ModRows", "ModsProviderOwner", "AddProviderRows", "AddHeldRows", "EntryOf",
            "ScanMods", "ModSummary", "RevealModRow", "NavigateModRows", "MoveModInput", "RestoreStockDefault", "RestoreScope",
            "FocusedModsProvider", "DrawModValues", "DrawModHeader", "DrawModRows", "RevealChange"]
    if "static std::string_view TargetName(" in (src / "app_mods_logs.cpp").read_text():
        mods.insert(mods.index("AddHeldRows"), "TargetName")
    if "static std::string ModStockLabel(" in (src / "app_mods_logs.cpp").read_text():
        mods.insert(mods.index("DrawModValues"), "ModStockLabel")
    i = mods.index("AddHeldRows")
    mods[i:i] = ["ModFieldId", "BuildModLines", "GroupModRows"]
    out.with_name("native-list.extracted.h").write_text("\n\n".join(
        find("app_widgets.cpp", name) for name in ("RowId", "KeepInView", "List")))
    out.with_name("native-mods-types.extracted.h").write_text(
        "\n\n".join(struct("app_internal.h", name) for name in ["ModRow", "ModLine", "ModInfo", "ModEntry", "ListOpts", "Change"]))
    out.with_name("native-item-type.extracted.h").write_text(struct("app_internal.h", "Item"))
    markers = ["MarkHolders", "Markers", "HolderOf", "RowsMarks"]
    page = ["Hidden", "Toggle", "AddRow", "AddPart", "AddCategory", "ItemsNow", "Items", "SetOpen", "SetCategoryOpen", "FocusAfter", "SetPageOpen", "PageOpen", "FocusRevealedField", "Reveal", "StockChanges", "ChangeCount", "Changes", "RevertChange", "ChangeId"]
    if "static PendingNativeReveal nativeReveal;" in provider_source:
        page.insert(page.index("Reveal"), "FocusNativeRow")
    views = ["DrawPendingSetting", "DrawChanges"]
    keys = ["ProviderFieldKeys", "ChangesKeys", "NextModEntry", "ModsKeys"]
    catalog = ["Category::Count"]
    if "bool IsCopiedProjectile(" in (src / "catalog.cpp").read_text():
        catalog.append("IsCopiedProjectile")
    out.with_name("native-catalog.extracted.h").write_text("\n\n".join(find("catalog.cpp", name) for name in catalog))
swap_catalog = ["IsCopiedProjectile", "SourceKind", "CopiedSourcePrefix", "SourceCategory", "FirstModSource", "WholeId",
                "StockSource", "Catalog::CopiedSourceSaveKey", "Catalog::CopiedSourceValue", "Catalog::SavedEntry", "Catalog::Entry"]
projectile_source = re.search(r"^static constexpr char PROJECTILE_SOURCE\[\].*;$",
                              (src / "catalog.cpp").read_text(), re.M).group()
out.with_name("startup-swap-catalog.extracted.h").write_text(
    projectile_source + "\n" + "\n\n".join(find("catalog.cpp", name) for name in swap_catalog))
swap = ["ReplayValue", "WantedValues", "HeldRows", "ReleaseModValue", "CopyDependency", "ReleasedModValue",
        "UndoValues", "SetValues", "ApplyModValues"]
swap_state = ""
if "void SavedSwapTableSettled(" in (src / "app.cpp").read_text():
    code = (src / "app.cpp").read_text()
    swap_state = "#define STARTUP_SWAP_EVENTS\n" + code[code.index("enum SavedSwapState"):code.index("static void SavedSwapTableSettled(")]
    swap = ["SavedSwapTableSettled", "RegisterSavedSwapReadiness", "NamedStartupSwap", "DeferSavedSwap"] + swap
    swap.insert(swap.index("WantedValues"), "AddWantedValue")
    swap += ["ApplyStartupValues", "CurrentSavedSwap", "ResolveStartupSwaps", "RestoreStartupSwaps"]
out.with_name("startup-swap.extracted.h").write_text(swap_state + "\n\n".join(find("app.cpp", name) for name in swap))
if swap_state:
    loader = "../mod-loader/hellforge_modloader.c"
    out.with_name("startup-swap-loader.extracted.h").write_text(
        "\n\n".join(find(loader, name) for name in ("Fire", "ApiOn", "WatchEntityDelta")))
out.write_text("\n\n".join([find("app_staging.cpp", "DecimalText"), find("app_staging.cpp", "NudgeStep")] +
                         [find("app_provider.cpp", name) for name in provider] +
                         [find("app_staging.cpp", name) for name in staging] +
                         [find("app_page.cpp", name) for name in page] +
                         [find("app_staging.cpp", name) for name in markers] +
                         [find("app_mods_logs.cpp", name) for name in mods] +
                         [find("app_views.cpp", name) for name in views] +
                         [find("app_keys.cpp", name) for name in keys] +
                         [find("app_browse.cpp", name) for name in footer]))
