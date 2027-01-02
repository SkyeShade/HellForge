/* Exercise the Mods projection and scoped actions through the registered editor. */
static int CheckModsItemGroups()
{
    Object a, b;
    a.name = b.name = "Calibration";
    a.id = "mod/calibration-a"; b.id = "mod/calibration-b";
    Row native; native.object = &a; native.label = "Native A";
    g_holders = {{&native, "test.owner"}};
    providerEntries.clear();
    const auto add = [](const Object* object, const char* key, const char* owner = "test.owner")
    {
        ProviderEntry entry;
        entry.object = object;
        entry.field = {owner, "demo", key, 1};
        entry.label = key;
        providerEntries.push_back(std::move(entry));
    };
    add(&b, "b1"); add(&a, "a1"); add(&b, "b2"); add(&a, "a2");
    add(nullptr, "modwide"); add(&a, "not-ours", "test.other");
    std::vector<ModInfo> list(2);
    list[0].id = "test.owner"; list[1].id = "test.other";
    AddHeldRows(list);
    const auto& rows = list[0].rows;
    assert(rows.size() == 6 && list[1].rows.size() == 1);
    if (rows[0].stock != &native || rows[1].provider.field.field != "a1" ||
        rows[2].provider.field.field != "a2" || rows[3].provider.field.field != "b1" ||
        rows[4].provider.field.field != "b2" || rows[5].Target() != nullptr)
    {
        std::cerr << "Mods interleaves different items with the same display name\n";
        return 1;
    }
    drawnIcons.clear();
    DrawModRows(list[0], {380, 90, 880, 500}, 1);
    assert(drawnIcons.size() == 2 && drawnIcons[0].object == &a && drawnIcons[1].object == &b);
    assert(g_cv.labels.at(0).first == "Étalonnage" && g_cv.labels.at(2).first == "Étalonnage");
    std::cout << "Mods groups exact item identities, keeps row order and maps headings separately: PASS\n";
    return 0;
}

static int CheckModNativeLinks()
{
    PartPage pages("handling");
    pages.first.label = pages.second.label = "Shared label";
    pages.first.link = "primary"; pages.second.link = "mounted";
    pages.HoldNative();
    g_view = MODS;
    ScanMods(true);
    ModsFor("test.native");
    auto restore = [](bool stage)
    {
        const auto& mod = *SelectedMod();
        return RestoreScope(mod, mod.lines.front(), stage);
    };
    Stage(&pages.second, 710);
    if (!restore(false) || !restore(true) || PendingOf(&pages.second))
    {
        std::cerr << "Item Restore omitted a distinct field with the same label\n";
        return 1;
    }
    Stage(&pages.first, 720); Stage(&pages.second, 730);
    assert(restore(true) && g_pending.empty());
    PressEnter(PlainModsKeys);
    assert(SelectedMod()->lines.size() == 3);
    g_cv.labels.clear();
    DrawModRows(*SelectedMod(), {380, 90, 880, 500}, 1);
    for (const char* label : {"Single · Shared label", "Mixed · Shared label"})
        assert(std::count_if(g_cv.labels.begin(), g_cv.labels.end(), [&](const auto& cell) { return cell.first == label; }) == 1);

    pages.kept.label = "Another name for the first field";
    pages.kept.link = pages.first.link;
    pages.kept.offset = pages.first.offset;
    g_catalog.siblings[&pages.first] = g_catalog.siblings[&pages.kept] = {&pages.first, &pages.kept};
    g_live[&pages.kept] = g_live[&pages.first];
    g_holders[&pages.kept] = "test.native";
    fixtureSaved = {&pages.first, &pages.second, &pages.kept};
    ScanMods(true);
    assert(SelectedMod()->rows.size() == 2 && "real aliases with different labels must not add a second Restore");
    assert(restore(true) && g_pending.size() == 2);
    const auto writes = WritePendingRows(BatchMode::Manual);
    assert(writes.size() == 2 && stockResets == 2);
    std::cout << "Native Mods Restore: both distinct links, one reset per shared link: PASS\n";
    return 0;
}

extern "C" uint64_t FixtureRegisterLegacyRestore(int, int);

static int CheckModLegacyRestore()
{
    BindPages();
    PartPage pages("handling");
    pages.first.component = "WeaponDataComponentData";
    assert(FixtureRegisterLegacyReset(1) && FixtureRegisterLegacyReset(0) && FixtureRegisterLegacyRestore(1, 1));
    RefreshOwnership(&pages.item, MODS);
    ScanMods(true);
    const auto rows = ModsFor("test.owner");
    if (rows.size() != 1 || rows.front().provider.field.group != "legacy_reset" || rows.front().Target() != &pages.item)
    {
        std::cerr << "An exact legacy field must appear on its item in Mods before opening Browse\n";
        return 1;
    }
    const auto field = rows.front().provider.field;
    RefreshOwnership(&pages.item, MODS);
    const auto* group = panel.FieldGroup(field.owner, field.group);
    assert(group && group->Drafts().empty());
    const auto& mod = *SelectedMod();
    assert(mod.lines.size() == 1 && mod.lines.front().Header() && RestoreScope(mod, mod.lines.front(), false));
    assert(RestoreScope(mod, mod.lines.front(), true) && !RestoreScope(mod, mod.lines.front(), false));
    assert(group->Drafts().size() == 1 && std::get<uint64_t>(group->Drafts().at("limit")) == 42);
    assert(FixturePlacedCalls(0) == 0 && FixturePlacedCalls(1) == 0 && FixturePlacedCalls(2) == 0);
    Apply(); panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 42 && FixturePlacedCalls(1) == 0 && FixturePlacedCalls(2) == 0);

    std::vector<ModInfo> list(2);
    list[0].id = "test.owner"; list[1].id = "test.foreign";
    AddHeldRows(list);
    assert(list[0].rows.size() == 1 && list[1].rows.size() == 1);
    assert(list[0].rows.front().provider.field.owner == list[0].id && list[1].rows.front().provider.field.owner == list[1].id);

    PartPage ambiguous("handling");
    ambiguous.item.id = "weapons/Other calibration";
    ambiguous.first.target = "Other calibration";
    ambiguous.first.component = "WeaponDataComponentData";
    ambiguous.item.page[0].key = ambiguous.item.id + "|c|handling";
    g_catalog.objects = {&pages.item, &ambiguous.item, &pages.neighbor};
    RefreshOwnership(&pages.item, MODS); ScanMods(true);
    assert(ModsFor("test.owner").empty() && "a resource attached to two existing pages has no exact Mods destination");
    ambiguous.item.id = pages.item.id;
    ambiguous.first.target = pages.first.target;
    ambiguous.item.page[0].key = pages.section;
    RefreshOwnership(&pages.item, MODS); ScanMods(true);
    assert(ModsFor("test.owner").empty() && "two pages with the same exact identity are still ambiguous");
    ambiguous.item.visible = false;
    RefreshOwnership(&pages.item, MODS); ScanMods(true);
    assert(ModsFor("test.owner").size() == 1);
    PressEnter(PlainModsKeys);
    g_modRow = 1;
    PressEnter(PlainModsKeys);
    const auto* focused = SettledSelection(pages.item, 5);
    assert(focused && focused->provider == field);
    FixtureUnloadAuthor();
    RefreshOwnership(&pages.item, MODS); ScanMods(true);
    assert(ModsFor("test.owner").empty() && !RestoreProviderDefault(field, true));
    std::cout << "Legacy Mods Restore: exact target on first open, one intent, owner and retirement isolation: PASS\n";
    return 0;
}

static int CheckModRestore()
{
    BindPages();
    PartPage pages("handling");
    assert(FixtureRegisterPlaced(pages.item.category.c_str(), pages.item.id.c_str(), "first", 0, 0, 1, ""));
    RefreshOwnership(&pages.item, BROWSE);
    auto* group = panel.FieldGroup("test.owner", "first");
    assert(group);
    const ProviderRow field{"test.owner", "first", "limit", group->Read()->id.generation};
    const auto& native = pages.first;
    const auto& other = pages.neighborStock;
    g_holders = {{&native, field.owner}, {&other, field.owner}, {&pages.kept, "test.native"}};
    g_live[&native] = {field.owner, 100};
    g_live[&other] = {field.owner, 100};
    RefreshOwnership(&pages.item, MODS);
    ScanMods(true);
    assert(ModsFor(field.owner).size() == 3);
    const auto& mod = *SelectedMod();
    assert(mod.lines.size() == 2 && mod.lines[0].end == 2 && mod.lines[0].Header());
    const auto header = mod.lines.front();
    assert(!RestoreScope(mod, header, false));
    Stage(&native, 410); Stage(&other, 690); Stage(&pages.kept, 510);
    StagePlaced("first", 71);
    assert(RestoreScope(mod, header, false) && g_pending.size() == 3 && ProviderDraftCount() == 1);
    assert(RestoreScope(mod, header, true));
    assert(!PendingOf(&native) && PendingOf(&other)->value == 690 && PendingOf(&pages.kept)->value == 510);
    assert(!ProviderDraftCount() && !RestoreScope(mod, header, false));
    assert(!FixturePlacedCalls(0) && !stockSaves && !stockResets);
    Discard();
    StagePlaced("first", 61);
    Apply(); panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedValue(0) == 61);
    fixtureSaved = {&native};
    Stage(&native, 370); StagePlaced("first", 71);
    g_modRow = 0;
    PressEnter(PlainModsKeys);
    assert(mod.lines.size() == 4 && !mod.lines[1].Header() && !mod.lines[2].Header());
    assert(RestoreScope(mod, mod.lines[2], true));
    assert(std::get<uint64_t>(group->Drafts().at("limit")) == 42 && PendingOf(&native)->value == 370);
    assert(!RestoreScope(mod, mod.lines[2], false) && RestoreScope(mod, header, false));
    hostLocked = true;
    assert(!RestoreScope(mod, header, true) && !PendingOf(&native)->reset);
    hostLocked = false;
    g_live[&native].mod = "test.other";
    assert(!RestoreScope(mod, header, true) && !PendingOf(&native)->reset);
    g_live[&native].mod = field.owner;
    assert(RestoreScope(mod, header, true) && PendingOf(&native)->reset);
    assert(!RestoreScope(mod, header, false));
    Stage(&other, 555);
    g_live[&native].mod = "test.other";
    Apply(); panel.Tick(); FixturePump(); panel.Tick();
    assert(!stockResets && stockSaves == 1 && lastStock == &other && g_errors.count(&native));
    assert(FixturePlacedValue(0) == 42 && !ProviderDraftCount());
    g_live[&native].mod = field.owner;
    assert(RestoreScope(mod, header, true));
    refuseReset = true;
    assert(WritePendingRows(BatchMode::Manual).empty() && g_errors.count(&native));
    refuseReset = false;
    pages.neighborStock.component = "CopiedProjectileLink";
    retarget = &native;
    Stage(&other, 520);
    assert(RestoreScope(mod, header, true));
    auto accepted = WritePendingRows(BatchMode::Manual);
    assert(accepted.size() == 1 && accepted.front().first == &other && !stockResets);
    retarget = nullptr;
    g_live[&native].mod = field.owner;
    g_live[&native].base = 300;
    Stage(&native, 400);
    assert(RestoreScope(mod, header, true) && !PendingOf(&native));
    g_live[&native].base = 100;
    assert(RestoreScope(mod, header, true));
    Apply();
    assert(stockResets == 1);
    auto snapshot = *group->Read();
    auto& value = snapshot.fields[0];
    value.definition.automatic = true;
    value.configured = value.effective = value.base = uint64_t{0};
    assert(group->Observe(snapshot));
    assert(RestoreScope(mod, mod.lines[2], true));
    assert(std::holds_alternative<Automatic>(group->Drafts().at(field.field)));
    assert(Changes().back().provider.now == "Auto");
    assert(!RestoreScope(mod, mod.lines[2], false));
    std::cout << "Mods item/field restores: drafts, saved, lock, stale holder, unrelated writes and explicit zero: PASS\n";
    return 0;
}

static int CheckModsInteraction()
{
    BindPages();
    PartPage pages("handling");
    pages.item.name = "Δ-" + std::string(160, 'a');
    pages.HoldNative();
    g_live[&pages.first].base = g_live[&pages.second].base = 100;
    RefreshOwnership(&pages.item, MODS);
    ScanMods(true);
    ModsFor("test.native");
    const auto draw = [](uint64_t click = 0) {
        footerButtons.clear();
        drawnIcons.clear();
        g_cv.labels.clear();
        footerClick = click;
        DrawModRows(*SelectedMod(), {380, 90, 880, 500}, 1);
        footerClick = 0;
    };
    iconsAvailable = false;
    draw();
    assert(g_cv.labels.front().second == 380 + 50);
    iconsAvailable = true;
    draw();
    assert(drawnIcons.size() == 1 && drawnIcons.front().object == &pages.item);
    const auto icon = drawnIcons.front();
    assert(icon.x > 380 + FX_LABEL + 11 && icon.y == 90 + 5 && icon.size == 32 - 10);
    assert(g_cv.labels.front().second > icon.x + icon.size);
    assert(g_cv.labels.front().first.find("Δ-A") == 0);
    assert(footerButtons.empty() && g_cv.labels.front().first.size() < pages.item.name.size());
    const uint64_t header = SelectedMod()->lines.at(0).id;
    draw(header);
    assert(SelectedMod()->lines.size() == 3 && g_view == MODS);
    Stage(&pages.second, 701);
    draw();
    assert(drawnIcons.size() == 1 && drawnIcons.front().object == &pages.item);
    assert(footerButtons.size() == 2);
    const auto group = footerButtons[0];
    const auto child = footerButtons[1];
    assert(g_cv.labels[1].second + 100 < group.at.x);
    assert(group.label == "RESTORE MOD DEFAULTS" && group.at.x + group.at.w == 1260 - 24);
    assert(child.label == "RESTORE MOD DEFAULT" && child.at.x + child.at.w < 380 + 280);
    const auto& lines = SelectedMod()->lines;
    assert(lines[0].id != group.id && lines[2].id != child.id);
    assert(g_cv.labels[2].second == 380 + 280 && g_cv.labels[3].second == 1260 - 170 && g_cv.labels[4].second == 1260 - 24);
    draw(child.id);
    assert(!PendingOf(&pages.second) && g_view == MODS && g_modRow == 0 && lines.size() == 3);
    draw();
    assert(footerButtons.empty());
    pressed = ImGuiKey_PageDown; PlainModsKeys(); pressed = ImGuiKey_None;
    assert(g_modRow == 1);
    const auto before = lines[1].id;
    Stage(&pages.first, 712);
    draw();
    const auto vanished = footerButtons[1].id;
    const auto* stale = SelectedMod()->rows[lines[1].first].stock;
    g_holders.erase(stale);
    Stage(&pages.second, 702);
    ScanMods(true);
    draw(vanished);
    draw(before);
    assert(g_modRow == 0 && g_view == MODS && g_pending.size() == 2);
    draw(header);
    assert(SelectedMod()->lines.size() == 1);
    draw();
    assert(footerButtons.size() == 1);
    draw(footerButtons[0].id);
    assert(SelectedMod()->lines.size() == 1 && g_view == MODS && g_pending.size() == 1 && PendingOf(stale));
    pressed = ImGuiKey_RightArrow; PlainModsKeys(); pressed = ImGuiKey_None;
    assert(SelectedMod()->lines.size() == 2);
    draw(SelectedMod()->lines[1].id);
    assert(g_modRow == 1 && g_view == MODS);
    draw(SelectedMod()->lines[1].id);
    assert(g_view == BROWSE);
    std::cout << "Mods list callbacks: restore geometry, hidden actions, refresh, keyboard, collapse and reveal: PASS\n";
    return 0;
}

static Group& PrepareControl(PartPage& pages)
{
    BindPages();
    assert(FixtureRegisterPlaced(pages.item.category.c_str(), pages.item.id.c_str(), "first", 0, 0, 1, ""));
    RefreshOwnership(&pages.item, BROWSE);
    auto* group = panel.FieldGroup("test.owner", "first");
    assert(group);
    paintedProvider = currentFocus = {"test.owner", "first", "limit", group->Read()->id.generation};
    return *group;
}

static void ObserveControl(Group& group, Type type, Value value)
{
    group.DiscardDrafts();
    auto snapshot = *group.Read();
    auto& field = snapshot.fields.front();
    field.definition.type = type;
    field.definition.min.reset();
    field.definition.max.reset();
    field.configured = field.effective = field.base = value;
    assert(group.Observe(std::move(snapshot)));
}

static void EnterNumber(const std::string& text, FixtureKey key = ImGuiKey_Enter)
{
    StartProviderEdit(currentFocus);
    std::vector<std::string> chars;
    for (char c : text) chars.emplace_back(1, c);
    pressed = key;
    assert(ProviderSettingsKeys(chars, false));
    pressed = ImGuiKey_None;
}

static int CheckModDecimal()
{
    PartPage pages("handling");
    auto& group = PrepareControl(pages);
    ObserveControl(group, Type::Real, 1.0);
    EnterNumber("-1,5");
    assert(!ProviderNumberOpen() && std::get<double>(group.Drafts().at("limit")) == -1.5);
    EnterNumber("2.75");
    assert(std::get<double>(group.Drafts().at("limit")) == 2.75);
    for (auto bad : {"1,2,3", "2,7.5", "1.2,5"})
    {
        EnterNumber(bad);
        assert(ProviderNumberOpen() && std::get<double>(group.Drafts().at("limit")) == 2.75);
        CloseProviderSettings();
    }
    ObserveControl(group, Type::Signed, int64_t{1});
    EnterNumber("-1,5");
    assert(ProviderNumberOpen() && !ProviderDraftCount());
    CloseProviderSettings();
    EnterNumber("-9223372036854775808");
    assert(std::get<int64_t>(group.Drafts().at("limit")) == INT64_MIN);
    ObserveControl(group, Type::Unsigned, uint64_t{1});
    EnterNumber("18446744073709551615");
    assert(std::get<uint64_t>(group.Drafts().at("limit")) == UINT64_MAX);
    EnterNumber("18446744073709551616");
    assert(ProviderNumberOpen() && std::get<uint64_t>(group.Drafts().at("limit")) == UINT64_MAX);
    std::cout << "Mod number keys: comma, dot, invalid mixed separators and exact 64-bit integer limits: PASS\n";
    return 0;
}

static int CheckModChanges()
{
    BindPages();
    PartPage pages("handling");
    for (unsigned owner : {0u, 1u})
        assert(FixtureRegisterCategory(pages.item.category.c_str(), pages.item.id.c_str(), owner, 0));
    assert(FixtureRegisterCategory(pages.item.category.c_str(), pages.item.id.c_str(), 0, 9));
    RefreshOwnership(&pages.item, BROWSE);
    auto* first = panel.FieldGroup("test.owner", "item_top");
    auto* second = panel.FieldGroup("test.foreign", "item_top");
    assert(first && second);
    Stage(&pages.kept, 840);
    assert(Changes().size() == 1);
    assert(first->Stage("opacity", 0.75) && second->Stage("opacity", 0.25));
    assert(ProviderDraftCount() == 2 && Changes().size() == 3);
    auto changes = Changes();
    const auto& one = changes[1]; const auto& two = changes[2];
    assert(ChangeCount() == 3 && changes.front().row == &pages.kept);
    assert(!one.row && one.provider.field.owner == "test.foreign" && one.provider.now == "0.25");
    assert(!two.row && two.provider.field.owner == "test.owner" && two.provider.now == "0.75");
    assert(one.provider.object == &pages.item && one.provider.field.field == two.provider.field.field);
    assert(ChangeId(one) != ChangeId(two));
    const auto draw = [](uint64_t click = 0) {
        g_view = CHANGES;
        footerClick = click;
        footerButtons.clear();
        g_cv.labels.clear();
        DrawChanges(0, 400);
        footerClick = 0;
    };
    g_change = 2;
    draw();
    assert(footerButtons.size() == 4 && footerButtons[2].label == "UNDO" && footerButtons[2].id != footerButtons[3].id);
    assert(g_cv.labels[1].first.find("3 pending") != std::string::npos);
    PressEnter(ChangesKeys);
    const auto* landed = SettledSelection(pages.item, 7);
    assert(landed && landed->provider == two.provider.field);
    hostLocked = true;
    draw();
    assert(footerButtons.size() == 3 && "read-only stock does not block mod Undo");
    const auto old = footerButtons[1].id;
    draw(old);
    assert(first->Drafts().size() == 1 && second->Drafts().empty() && PendingOf(&pages.kept));
    draw(old);
    assert(ProviderDraftCount() == 1 && ChangeCount() == 2);
    pressed = ImGuiKey_Backspace; ChangesKeys(); pressed = ImGuiKey_None;
    assert(!ProviderDraftCount() && ChangeCount() == 1 && PendingOf(&pages.kept));
    hostLocked = false;
    assert(first->Stage("limit", uint64_t{92}));
    assert(panel.Queue("test.owner", "item_top"));
    draw();
    assert(!Changes().back().canUndo && footerButtons.size() == 2);
    pressed = ImGuiKey_Backspace; ChangesKeys(); pressed = ImGuiKey_None;
    assert(first->Drafts().size() == 1);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(!ProviderDraftCount() && ChangeCount() == 1);
    RevertChange(two);
    assert(!ProviderDraftCount() && "old Undo must not stage a reset");
    RefreshOwnership(&pages.item, MODS);
    ScanMods(true);
    ModsFor("test.owner");
    RefreshOwnership(&pages.item, MODS);
    auto* wide = panel.FieldGroup("test.owner", "untargeted_control");
    assert(wide && wide->Stage("limit", uint64_t{33}));
    g_change = 1;
    draw();
    assert(!Changes()[1].provider.object && Changes()[1].provider.now == "33");
    PressEnter(ChangesKeys);
    assert(g_view == MODS && FocusedModsProvider() == Changes()[1].provider.field);
    assert(first->Stage("limit", uint64_t{80}));
    draw();
    FixtureUnloadAuthor(); RefreshOwnership(&pages.item, CHANGES);
    assert(ChangeCount() == 1 && !ProviderDraftCount() && PendingOf(&pages.kept));
    std::cout << "Changes: owner-scoped drafts, field navigation, mod-wide rows, Undo and queued/retired isolation: PASS\n";
    return 0;
}

static int CheckModArrows()
{
    PartPage pages("handling");
    auto& group = PrepareControl(pages);
    const auto nudge = [](FixtureKey key, bool shift = false, bool ctrl = false)
    {
        pressed = key;
        ProviderFieldKeys(currentFocus, shift, ctrl);
        pressed = ImGuiKey_None;
    };
    assert(FixtureRegisterPlaced(pages.item.category.c_str(), pages.item.id.c_str(), "second", 0, 1, 2, ""));
    RefreshOwnership(&pages.item, BROWSE);
    g_focus = FIELDS;
    StagePlaced("second", 51);
    Stage(&pages.kept, 470);
    nudge(ImGuiKey_RightArrow);
    assert(std::get<uint64_t>(group.Drafts().at("limit")) == 43 && ChangeCount() == 3);
    nudge(ImGuiKey_LeftArrow);
    const auto changes = Changes();
    const bool onlyOthers = group.Drafts().empty() && changes.size() == 2 && changes[0].row == &pages.kept &&
        changes[1].provider.field.group == "second" && g_focus == FIELDS;
    Apply(); panel.Tick();
    for (int tick = 0; tick < 2; ++tick) { FixturePump(); panel.Tick(); }
    assert(FixturePlacedCalls(1) == 1 && FixturePlacedValue(1) == 51 && stockSaves == 1);
    if (!onlyOthers || FixturePlacedCalls(0))
    {
        std::cerr << "Nudging back to the configured number must clear only its draft; callbacks: " << FixturePlacedCalls(0) << '\n';
        return 1;
    }
    ObserveControl(group, Type::Real, 1.0);
    g_focus = FIELDS;
    g_field = 2;
    EnterNumber("23,5", ImGuiKey_UpArrow);
    assert(!ProviderNumberOpen() && g_field == 1 && std::get<double>(group.Drafts().at("limit")) == 23.5);
    EnterNumber("32", ImGuiKey_DownArrow);
    assert(!ProviderNumberOpen() && g_field == 2 && std::get<double>(group.Drafts().at("limit")) == 32);
    EnterNumber("1,,2", ImGuiKey_UpArrow);
    assert(!ProviderNumberOpen() && g_field == 1 && std::get<double>(group.Drafts().at("limit")) == 32);
    nudge(ImGuiKey_RightArrow);
    assert(std::get<double>(group.Drafts().at("limit")) == 33);
    nudge(ImGuiKey_LeftArrow, true);
    assert(g_focus == FIELDS && std::get<double>(group.Drafts().at("limit")) == 23);
    nudge(ImGuiKey_LeftArrow, false, true);
    assert(std::get<double>(group.Drafts().at("limit")) == 22.9);
    ObserveControl(group, Type::Unsigned, UINT64_MAX);
    nudge(ImGuiKey_RightArrow);
    assert(!ProviderDraftCount());
    nudge(ImGuiKey_LeftArrow);
    assert(std::get<uint64_t>(group.Drafts().at("limit")) == UINT64_MAX - 1);
    nudge(ImGuiKey_RightArrow, true);
    assert(group.Drafts().empty());
    ObserveControl(group, Type::Signed, INT64_MIN);
    nudge(ImGuiKey_LeftArrow, true);
    assert(!ProviderDraftCount());
    nudge(ImGuiKey_RightArrow, true, true);
    assert(std::get<int64_t>(group.Drafts().at("limit")) == INT64_MIN + 1);
    nudge(ImGuiKey_LeftArrow);
    assert(group.Drafts().empty());
    {
        auto initial = *group.Read();
        auto automatic = initial;
        auto& field = automatic.fields.front();
        field.definition.automatic = true;
        field.base = field.effective = int64_t{0};
        field.configured = Automatic{};
        assert(group.Observe(std::move(automatic)));
        nudge(ImGuiKey_RightArrow);
        nudge(ImGuiKey_LeftArrow);
        assert(std::get<int64_t>(group.Drafts().at("limit")) == 0 && ChangeCount() == 1);
        assert(group.Observe(std::move(initial)));
    }
    ObserveControl(group, Type::Unsigned, uint64_t{20});
    auto sample = *group.Read();
    sample.fields.front().definition.min = uint64_t{18};
    sample.fields.front().definition.max = uint64_t{21};
    assert(group.Observe(sample));
    nudge(ImGuiKey_RightArrow, true);
    assert(std::get<uint64_t>(group.Drafts().at("limit")) == 21);
    nudge(ImGuiKey_LeftArrow, true);
    assert(std::get<uint64_t>(group.Drafts().at("limit")) == 18);
    StartProviderEdit(currentFocus);
    pressed = ImGuiKey_DownArrow;
    currentFocus = {};
    assert(ProviderSettingsKeys({}, false) && g_field == 1 && !inputIdentity);
    currentFocus = paintedProvider;
    pressed = ImGuiKey_None;
    ObserveControl(group, Type::Bool, false);
    nudge(ImGuiKey_LeftArrow);
    assert(!ProviderDraftCount() && g_focus == OBJECTS);
    assert(FixtureRegisterCategory(pages.item.category.c_str(), pages.item.id.c_str(), 0, 9));
    RefreshOwnership(&pages.item, MODS);
    ScanMods(true);
    ModsFor("test.owner");
    RefreshOwnership(&pages.item, MODS);
    ScanMods(true);
    auto* wide = panel.FieldGroup("test.owner", "untargeted_control");
    assert(wide);
    const int owner = g_modEntry;
    const auto& lines = SelectedMod()->lines;
    g_modRow = (int)lines.size() - 2;
    currentFocus = paintedProvider = FocusedModsProvider();
    assert(currentFocus.field == "limit");
    EnterNumber("15", ImGuiKey_DownArrow);
    assert(!ProviderNumberOpen() && std::get<uint64_t>(wide->Drafts().at("limit")) == 15);
    assert(g_modEntry == owner && FocusedModsProvider().field == "opacity");
    currentFocus = paintedProvider = FocusedModsProvider();
    EnterNumber("0,3", ImGuiKey_DownArrow);
    assert(g_modEntry == owner && FocusedModsProvider().field == "opacity" && g_field == 1);
    pressed = ImGuiKey_LeftArrow; PlainModsKeys(); pressed = ImGuiKey_None;
    assert(std::abs(std::get<double>(wide->Drafts().at("opacity")) - 0.29) < 1e-12);
    pressed = ImGuiKey_PageUp; PlainModsKeys(); pressed = ImGuiKey_None;
    assert(FocusedModsProvider().field == "limit");
    currentFocus = paintedProvider = FocusedModsProvider();
    EnterNumber("16", ImGuiKey_UpArrow);
    assert(g_modEntry == owner && FocusedModsProvider().field == "limit");
    pressed = ImGuiKey_UpArrow; PlainModsKeys(); pressed = ImGuiKey_None;
    assert(g_modEntry != owner && "outside text input, Up still selects the previous mod");
    std::cout << "Mod numeric inputs: confirm, move, nudge with modifiers, limits and Mods navigation: PASS\n";
    return 0;
}

static int CheckModArrowFallback()
{
    PartPage pages("handling");
    auto& group = PrepareControl(pages);
    ObserveControl(group, Type::Unsigned, uint64_t{20});
    const auto left = [&]()
    {
        g_focus = FIELDS;
        pressed = ImGuiKey_LeftArrow;
        ProviderFieldKeys(currentFocus, false, false);
        pressed = ImGuiKey_None;
    };
    paintedProvider = {};
    left();
    assert(g_focus == FIELDS && group.Drafts().empty() && "an arrow on stale painted focus must not edit or navigate");
    paintedProvider = currentFocus;
    const auto original = *group.Read();
    auto sample = original;
    auto& value = sample.fields.front();
    value.configured = value.effective = Unavailable{};
    assert(group.Observe(sample));
    left();
    const bool unavailableLeft = g_focus == OBJECTS && group.Drafts().empty();
    paintedProvider = {};
    left();
    assert(g_focus == FIELDS && group.Drafts().empty());
    paintedProvider = currentFocus;
    value.definition.automatic = true;
    value.configured = Automatic{};
    assert(group.Observe(sample));
    left();
    const bool autoLeft = g_focus == OBJECTS && group.Drafts().empty();
    sample = original;
    sample.fields.front().editable = false;
    assert(group.Observe(sample));
    left();
    const bool readOnlyLeft = g_focus == OBJECTS && group.Drafts().empty();
    sample.fields.front().editable = true;
    assert(group.Observe(sample));
    assert(group.Stage("limit", uint64_t{22}) && group.Submit() && !group.CanEdit());
    left();
    const bool queuedLeft = g_focus == OBJECTS && std::get<uint64_t>(group.Drafts().at("limit")) == 22;
    if (!readOnlyLeft) std::cerr << "Left must return to Objects on a read-only number.\n";
    if (!queuedLeft) std::cerr << "Left must return to Objects without changing a queued number.\n";
    if (!unavailableLeft || !autoLeft) std::cerr << "Left must return to Objects when no number can be nudged.\n";
    if (!readOnlyLeft || !queuedLeft || !unavailableLeft || !autoLeft) return 1;
    std::cout << "Mod arrow fallback: unavailable, read-only and queued numbers return to Objects; stale edits cannot move focus: PASS\n";
    return 0;
}

static int CheckModToggle()
{
    PartPage pages("handling");
    auto& group = PrepareControl(pages);
    Stage(&pages.kept, 470);
    for (bool saved : {false, true})
    {
        ObserveControl(group, Type::Bool, saved);
        StartProviderEdit(currentFocus);
        assert(ProviderDraftCount() == 1 && std::get<bool>(group.Drafts().at("limit")) != saved);
        StartProviderEdit(currentFocus);
        assert(!ProviderDraftCount() && PendingOf(&pages.kept) && ChangeCount() == 1);
    }
    auto snapshot = *group.Read();
    auto& field = snapshot.fields.front();
    field.definition.automatic = true;
    field.base = field.effective = false;
    field.configured = Automatic{};
    assert(group.Observe(snapshot));
    StartProviderEdit(currentFocus);
    StartProviderEdit(currentFocus);
    assert(ProviderDraftCount() == 1 && !std::get<bool>(group.Drafts().at("limit")) && ChangeCount() == 2);
    assert(RestoreProviderDefault(currentFocus, true) && !ProviderDraftCount());
    std::cout << "Toggle: restoring a saved boolean clears only that edit; false stays distinct from AUTO: PASS\n";
    return 0;
}
