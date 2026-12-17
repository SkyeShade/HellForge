/* Exact loader registration through rendered Item projection and real MODS/F8 input routing. */
extern "C" uint64_t FixtureRegisterCategory(const char*, const char*, unsigned, unsigned);
extern "C" void FixtureUnloadForeign(void);

static std::vector<Item> ItemCategories(const Object& page, int fields)
{
    const auto& items = Browse(page, fields);
    std::vector<Item> categories;
    for (const auto& item : items)
        if (item.header && item.title == "Controls") categories.push_back(item);
    return categories;
}

static ProviderRow OwnedItemField(const Object& page, int count, const std::string& owner, const std::string& field)
{
    const auto& items = Browse(page, count);
    for (const auto& item : items)
        if (item.provider.owner == owner && item.provider.group == "item_top" && item.provider.field == field)
        {
            assert(item.depth == 1 && !item.row);
            return item.provider;
        }
    return {};
}

static void CheckCategoryReveal(PartPage& pages, const std::string& header, const ProviderRow& link)
{
    RefreshOwnership(&pages.neighbor, MODS); ScanMods(false);
    const auto owned = ModsFor(link.owner);
    const auto it = std::find_if(owned.begin(), owned.end(), [&](const ModRow& row) { return row.provider.field == link; });
    assert(it != owned.end() && it->provider.object == &pages.item && it->provider.section.empty() &&
           it->provider.header == header && it->provider.label == std::string("Controls") + SEP + "Author setting");
    OpenModField((int)std::distance(owned.begin(), it));
    const auto* landed = SettledSelection(pages.item, 8);
    assert(landed && landed->provider == link && g_open.count(header) && !g_open.count(pages.section));
    SetPageOpen(&pages.item, false);
    const auto& now = Browse(pages.item, 8);
    assert(!PageOpen(&pages.item) && now[g_field].key == header && "collapse all focuses the surviving authored category");
    SetPageOpen(&pages.item, true);
    assert(PageOpen(&pages.item) && now[g_field].header);
    SetPageOpen(&pages.item, false);
}

static int CheckItemCategories()
{
    BindPages();
    PartPage pages("handling");
    const char* nav = pages.item.category.c_str();
    const char* page = pages.item.id.c_str();
    for (unsigned invalid = 1; invalid <= 8; ++invalid)
        assert(!FixtureRegisterCategory(nav, page, 0, invalid));
    for (unsigned invalid = 10; invalid <= 12; ++invalid)
        assert(!FixtureRegisterCategory(nav, page, 0, invalid));
    assert(FixtureRegisterPage(nav, page, 0)); /* Existing empty target_section remains depth 1. */
    assert(FixtureRegisterCategory(nav, page, 0, 9)); /* Legal untargeted entry must not crash marking. */
    if (!FixtureRegisterCategory(nav, page, 1, 0) || !FixtureRegisterCategory(nav, page, 0, 0))
    {
        std::cerr << "Top-level registration rejected a valid exact item target\n";
        return 1;
    }
    RefreshOwnership(&pages.item, BROWSE);
    assert(ModMarked(Markers(), pages.item) && CategoryModMarked(Markers(), nav) && !ModMarked(Markers(), pages.neighbor));
    auto closed = Browse(pages.item, 8);
    assert(closed.size() == 4 && closed[0].count == 3 && !closed[0].providerFields);
    assert(closed[1].header && closed[1].depth == 1 && !closed[1].category &&
           closed[1].title == "Page-local tuning");
    const auto tops = ItemCategories(pages.item,8);
    assert(tops.size() == 2 && tops[0].key != tops[1].key);
    assert(tops[0].providerOwner == "test.owner" && tops[1].providerOwner == "test.foreign");
    for (const auto& section : tops)
        assert(section.category && section.depth == 0 && section.providerFields && !section.open &&
               section.count == 2 && !section.providerOwner.empty() && section.rows.empty());
    assert(Browse(pages.neighbor, 1).size() == 1);
    Object sameId = pages.item;
    sameId.category = "secondary";
    g_catalog.objects.push_back(&sameId);
    RefreshOwnership(&sameId, BROWSE);
    assert(ItemCategories(sameId, 3).empty() && !ModMarked(Markers(), sameId) && !CategoryModMarked(Markers(), "secondary"));
    RefreshOwnership(&pages.item, BROWSE);
    Toggle(tops[0].key, 1);
    auto opened = Browse(pages.item, 8);
    assert(opened[3].provider.field == "opacity" && opened[4].provider.field == "limit" &&
           opened[3].provider.owner == "test.owner" && !opened[5].open);
    const auto link = OwnedItemField(pages.item, 8, "test.owner", "limit");
    assert(link && !OwnedItemField(pages.item, 8, "test.foreign", "active"));
    Toggle(tops[0].key, 0);
    CheckCategoryReveal(pages, tops[0].key, link);

    pages.item.visible = false;
    RefreshOwnership(&pages.neighbor, BROWSE);
    const auto orphaned = [](const ProviderEntry& e) { return e.field.group == "item_top"; };
    assert(std::none_of(ProviderEntries().begin(), ProviderEntries().end(), orphaned));
    pages.item.visible = true;
    Object duplicate = pages.item;
    g_catalog.objects.push_back(&duplicate);
    RefreshOwnership(&pages.item, BROWSE);
    assert(ItemCategories(pages.item,3).empty() && !ModMarked(Markers(), pages.item));
    assert(std::none_of(ProviderEntries().begin(), ProviderEntries().end(), orphaned));
    g_catalog.objects.pop_back();
    RefreshOwnership(&pages.item, BROWSE);

    auto* group = panel.FieldGroup(link.owner, link.group);
    assert(group && group->Stage(link.field, uint64_t{91}));
    g_pending[&pages.first] = {700, false};
    ApplyProvider(link);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 1 && FixtureValue(0) == 91 && FixtureBatches(1) == 0 &&
           stockSaves == 0 && g_pending.at(&pages.first).value == 700);
    assert(group->Stage(link.field, uint64_t{92}));
    ApplyProvider(link);
    panel.Tick(); /* Leave the queued callback for the retirement path to cancel. */
    FixtureUnloadAuthor(); FixturePump(); RefreshOwnership(&pages.item, BROWSE);
    const auto leftover = ItemCategories(pages.item, 5);
    assert(leftover.size() == 1 && leftover[0].key == tops[1].key && FixtureBatches(0) == 1);
    Toggle(leftover[0].key, 1);
    const auto foreign = OwnedItemField(pages.item, 5, "test.foreign", "active");
    assert(foreign && Browse(pages.item, 5)[2].provider == foreign);
    FixtureUnloadForeign(); RefreshOwnership(&pages.item, BROWSE);
    assert(ItemCategories(pages.item, 3).empty() && !ModMarked(Markers(), pages.item));
    assert(FixtureRegisterCategory(nav, "weapons/Missing target", 0, 0));
    RefreshOwnership(&pages.item, BROWSE);
    assert(std::none_of(ProviderEntries().begin(), ProviderEntries().end(), orphaned));
    FixtureUnloadAuthor();
    assert(FixtureRegisterCategory("secondary", page, 0, 0));
    RefreshOwnership(&sameId, BROWSE);
    const auto otherPage = ItemCategories(sameId, 5);
    assert(otherPage.size() == 1 && otherPage[0].key != tops[0].key && !otherPage[0].open);
    FixtureUnloadAuthor();
    assert(FixtureRegisterCategory(nav, page, 0, 0));
    RefreshOwnership(&pages.item, BROWSE);
    assert(ItemCategories(pages.item, 5).front().key == tops[0].key);
    Toggle(tops[0].key, 1);
    const auto newLink = OwnedItemField(pages.item, 5, "test.owner", "limit");
    assert(newLink && newLink.generation != link.generation);
    assert(panel.FieldGroup(newLink.owner, newLink.group)->Stage(newLink.field, uint64_t{93}));
    ApplyProvider(link); panel.Tick(); FixturePump(); panel.Tick();
    assert(FixtureBatches(0) == 1 && g_pending.at(&pages.first).value == 700);
    std::cout << "Top-level item categories: exact registry, collapsed badge/counts, legacy/untargeted routes, reveal, isolation and retirement: PASS\n";
    return 0;
}

extern "C" uint64_t FixtureRegisterPlaced(const char*, const char*, const char*, unsigned, unsigned, unsigned, const char*);
extern "C" unsigned FixturePlacedCalls(unsigned);
extern "C" unsigned FixturePlacedValue(unsigned);

static std::string PlacedHeader(const std::string& owner, const std::string& group)
{
    for (const auto& entry : ProviderEntries())
        if (entry.field.owner == owner && entry.field.group == group) return entry.header;
    return {};
}

static std::vector<std::string> SectionHeaders(const std::vector<Item>& items)
{
    std::vector<std::string> keys;
    for (const auto& row : items)
        if (row.header && row.category) keys.push_back(row.key);
    return keys;
}

static void StagePlaced(const char* group, uint64_t v)
{
    auto* ownerGroup = panel.FieldGroup("test.owner", group);
    assert(ownerGroup && ownerGroup->Stage("limit", Value{v}));
}

static int CheckCategoryPlacement()
{
    BindPages();
    PartPage pages("handling");
    const auto fire = pages.section;
    const auto ammo = pages.item.id + "|c|ammo";
    auto bank = pages.item.page.front();
    bank.key = ammo; bank.parts.resize(1);
    bank.parts.front().key = ammo + "|p|one";
    bank.parts.front().rows = {&pages.kept};
    pages.item.page.front().parts[1].rows.pop_back();
    pages.item.page.push_back(bank); /* Same stock display title, two distinct author-facing keys. */
    const auto add = [&](const char* name, unsigned owner, unsigned slot, unsigned slotKind, const char* anchor) {
        return FixtureRegisterPlaced(pages.item.category.c_str(), pages.item.id.c_str(), name, owner, slot, slotKind, anchor);
    };
    constexpr unsigned first=1, last=2, before=3, after=4; /* Wire constants; also run against held prototype. */
    if (!add("before_ammo", 0, 0, before, "ammo"))
    {
        std::cerr << "Valid BEFORE category rejected by unpositioned prototype\n";
        return 1;
    }
    assert(add("first", 0, 1, first, "") && add("last", 0, 2, last, ""));
    assert(add("after_fire", 0, 3, after, "handling") && add("after_ammo", 1, 4, after, "ammo"));
    assert(add("before_fire", 1, 5, before, "handling"));
    assert(add("after_fire", 1, 6, after, "handling")); /* Same title and key under different owners. */
    assert(!add("bad", 0, 7, first, "ammo") && !add("bad", 0, 7, before, "") &&
           !add("bad", 0, 7, 99, "ammo") && !add("bad", 0, 7, before, "c|ammo"));
    assert(add("missing", 0, 7, after, "absent"));
    assert(FixtureRegisterPage(pages.item.category.c_str(), pages.item.id.c_str(), 4));
    RefreshOwnership(&pages.item, BROWSE);
    const auto firstKey = PlacedHeader("test.owner", "first");
    const auto lastKey = PlacedHeader("test.owner", "last");
    const auto beforeFire = PlacedHeader("test.foreign", "before_fire");
    const auto beforeAmmo = PlacedHeader("test.owner", "before_ammo");
    const auto afterFire = PlacedHeader("test.owner", "after_fire");
    const auto afterFireOther = PlacedHeader("test.foreign", "after_fire");
    const auto afterAmmo = PlacedHeader("test.foreign", "after_ammo");
    assert(PlacedHeader("test.owner", "missing").empty() && !afterFire.empty() && afterFire != afterFireOther);
    const std::vector<std::string> order{firstKey,beforeFire,fire,afterFireOther,afterFire,beforeAmmo,ammo,afterAmmo,lastKey};
    const auto& closed = Browse(pages.item, 11);
    assert(SectionHeaders(closed) == order && closed.size() == order.size());
    assert(Header(closed, firstKey)->depth == 0 && Header(closed, firstKey)->providerFields &&
           Header(closed, firstKey)->count == 1);
    Toggle(fire, 1); Toggle(ammo, 1); Toggle(bank.parts.front().key, 1);
    const auto stockGroup = AuthorGroups(pages.item);
    const auto subgroup = std::find_if(stockGroup.begin(), stockGroup.end(), [&](const AuthoredGroup& g) { return g.section == fire; });
    assert(subgroup != stockGroup.end());
    Toggle(AuthorGroupKey(*subgroup), 1);
    Toggle(afterFire, 1);
    const auto expanded = Browse(pages.item, 11);
    assert(SectionHeaders(expanded) == order && !Header(expanded, beforeAmmo)->open && Header(expanded, afterFire)->open);
    auto at = [&](const auto& predicate) { return std::find_if(expanded.begin(), expanded.end(), predicate); };
    const auto nestedRow = at([](const Item& row) { return row.provider.group == "page"; });
    const auto newRow = at([](const Item& row) { return row.provider.group == "after_fire" && row.provider.owner == "test.owner"; });
    const auto stockAmmoRow = at([&](const Item& row) { return row.row == &pages.kept; });
    assert(nestedRow < at([&](const Item& row) { return row.key == afterFireOther; }));
    assert(newRow != expanded.end() && newRow->depth == 1 && newRow < at([&](const Item& row) { return row.key == ammo; }));
    assert(stockAmmoRow < at([&](const Item& row) { return row.key == afterAmmo; }));
    StagePlaced("after_fire", 61); StagePlaced("before_ammo", 75);
    ApplyProvider(newRow->provider);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(3) == 1 && FixturePlacedValue(3) == 61 && !FixturePlacedCalls(0) && !FixturePlacedCalls(6));
    assert(std::get<uint64_t>(panel.FieldGroup("test.owner","before_ammo")->Drafts().at("limit")) == 75);

    Toggle(ammo, 0); Toggle(fire, 0);
    RefreshOwnership(&pages.neighbor, MODS); ScanMods(false);
    const auto owned = ModsFor("test.owner");
    const auto link = std::find_if(owned.begin(), owned.end(), [](const ModRow& row) { return row.provider.field.group == "before_ammo"; });
    assert(link != owned.end() && link->provider.section.empty());
    OpenModField((int)std::distance(owned.begin(), link));
    const auto* selected = SettledSelection(pages.item, 11);
    assert(selected && selected->provider.group == "before_ammo" && g_open.count(beforeAmmo) && !g_open.count(ammo));
    ApplyProvider(selected->provider);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 75 && FixturePlacedCalls(3) == 1);

    pages.item.page.push_back(pages.item.page.front());
    RefreshOwnership(&pages.item, BROWSE);
    assert(PlacedHeader("test.owner","after_fire").empty() && PlacedHeader("test.foreign","before_fire").empty());
    assert(PlacedHeader("test.owner","before_ammo") == beforeAmmo);
    std::cout << "Authored category placement: exact anchors, first/last, same-name owners/stock titles, scoped Apply and reveal: PASS\n";
    return 0;
}
static int CheckCombinedApply(int route)
{
    BindPages();
    PartPage pages("handling");
    const auto nav = pages.item.category.c_str(), page = pages.item.id.c_str();
    assert(FixtureRegisterPlaced(nav, page, "first", 0, 0, 1, ""));
    assert(FixtureRegisterPlaced(nav, page, "second", 0, 1, 2, ""));
    assert(FixtureRegisterPlaced(nav, page, "other", 1, 2, 2, ""));
    RefreshOwnership(&pages.item, BROWSE);
    Toggle(PlacedHeader("test.owner", "first"), 1);
    const auto& shown = Browse(pages.item, 6);
    for (int i = 0; i < (int)shown.size(); ++i)
        if (shown[i].provider.group == "first") { g_field = i; g_focus = FIELDS; paintedProvider = currentFocus = shown[i].provider; }
    assert(paintedProvider);
    StagePlaced("first", 41); StagePlaced("second", 42);
    assert(panel.FieldGroup("test.foreign", "other")->Stage("limit", Value{uint64_t{43}}));
    g_pending[&pages.first] = {700, false};
    if (route == 2 || route == 3)
    {
        StartProviderEdit(paintedProvider);
        buffer = "-"; replaceOnType = false;
        if (route == 3) currentFocus = {};
    }
    if (route == 4) hostLocked = true;
    if (route) ApplyFocusedShortcut(); else Apply();
    panel.Tick();
    FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) + FixturePlacedCalls(1) + FixturePlacedCalls(2) == 1);
    for (int tick = 0; tick < 3; ++tick) { FixturePump(); panel.Tick(); }
    if (route >= 2)
    {
        assert(FixturePlacedCalls(1) == 1 && FixturePlacedCalls(2) == 1);
        if (route == 4) assert(FixturePlacedCalls(0) == 1 && stockSaves == 0 && g_pending.at(&pages.first).value == 700);
        else assert(FixturePlacedCalls(0) == 0 && stockSaves == 1 && g_pending.empty() &&
                    std::get<uint64_t>(panel.FieldGroup("test.owner", "first")->Drafts().at("limit")) == 41);
        std::cout << "Combined Apply: invalid/stale active or Host-locked stock isolated from valid edits: PASS\n";
        return 0;
    }
    if (FixturePlacedCalls(0) != 1 || FixturePlacedCalls(1) != 1 || FixturePlacedCalls(2) != 1 ||
        stockSaves != 1 || !g_pending.empty())
    {
        std::cerr << "Combined Apply did not drain both valid provider owners and stock: "
                  << FixturePlacedCalls(0) << "," << FixturePlacedCalls(1) << "," << FixturePlacedCalls(2) << "," << stockSaves << "\n";
        return 1;
    }
    assert(FixturePlacedValue(0) == 41 && FixturePlacedValue(1) == 42 && FixturePlacedValue(2) == 43);
    std::cout << "Combined Apply: three typed groups (two owners) and stock once: PASS\n";
    return 0;
}

static int CheckDeclaredReset()
{
    BindPages();
    PartPage pages("handling");
    assert(FixtureRegisterPlaced(pages.item.category.c_str(), pages.item.id.c_str(), "first", 0, 0, 1, ""));
    RefreshOwnership(&pages.item, BROWSE);
    Toggle(PlacedHeader("test.owner", "first"), 1);
    const auto& shown = Browse(pages.item, 4);
    ProviderRow row;
    for (const auto& item : shown)
        if (item.provider.group == "first") row = item.provider;
    assert(row);
    StagePlaced("first", 60);
    ApplyProvider(row);
    panel.Tick(); FixturePump(); panel.Tick();
    auto* group = panel.FieldGroup(row.owner, row.group);
    assert(group && FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 60);
    ResetProviderField(row);
    if (!group->Drafts().count("limit"))
    {
        std::cerr << "Declared typed author default cannot be staged without AUTO opt-in\n";
        return 1;
    }
    const auto view = ProviderDisplay(row);
    assert(view && view->value == "42" && view->staged);
    assert(std::get<uint64_t>(group->Drafts().at("limit")) == 42);
    ApplyProvider(row);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 2 && FixturePlacedValue(0) == 42);
    std::cout << "Declared concrete author default: existing Reset callback stages and applies without AUTO: PASS\n";
    return 0;
}

extern "C" void FixtureRefusePlaced(int);
extern "C" uint64_t FixtureRegisterResetEnum(const char*, const char*, unsigned);
extern "C" unsigned FixtureResetFlags(unsigned);
extern "C" unsigned FixtureResetValue(unsigned);
extern "C" unsigned FixtureResetCalls(unsigned);

static int CheckCombinedReceipt(bool retired)
{
    BindPages();
    PartPage pages("handling");
    const auto nav = pages.item.category.c_str(), page = pages.item.id.c_str();
    assert(FixtureRegisterPlaced(nav, page, "first", 0, 0, 1, ""));
    assert(FixtureRegisterPlaced(nav, page, "other", 1, 2, 2, ""));
    RefreshOwnership(&pages.item, BROWSE);
    StagePlaced("first", 41);
    assert(panel.FieldGroup("test.foreign", "other")->Stage("limit", Value{uint64_t{43}}));
    g_pending[&pages.first] = {700, false};
    if (!retired) FixtureRefusePlaced(0);
    Apply(); panel.Tick();
    if (retired) FixtureUnloadAuthor();
    for (int tick = 0; tick < 4; ++tick) { FixturePump(); panel.Tick(); }
    const auto issues = panel.TakeApplyIssues();
    assert(FixturePlacedCalls(2) == 1 && stockSaves == 1 && g_pending.empty());
    if (retired)
        assert(issues.expiredDrafts == 1 && issues.refusedGroups == 0 && FixturePlacedCalls(0) == 0 &&
               !panel.FieldGroup("test.owner", "first"));
    else
    {
        const auto* group = panel.FieldGroup("test.owner", "first");
        assert(issues.refusedGroups == 1 && issues.expiredDrafts == 0 && FixturePlacedCalls(0) == 1 &&
               group && group->LastOutcome() == Outcome::Refused && group->Drafts().count("limit"));
    }
    const auto repeated = panel.TakeApplyIssues();
    assert(!repeated.expiredDrafts && !repeated.refusedGroups && !repeated.unsavedGroups);
    std::cout << "Combined Apply receipts: real refusal retains drafts; retirement expires them; independent work applies: PASS\n";
    return 0;
}

static int CheckEnumReset()
{
    BindPages();
    PartPage pages("handling");
    assert(FixtureRegisterResetEnum(pages.item.category.c_str(), pages.item.id.c_str(), 0));
    assert(FixtureRegisterResetEnum(pages.item.category.c_str(), pages.item.id.c_str(), 1));
    RefreshOwnership(&pages.item, BROWSE);
    Toggle(PlacedHeader("test.owner", "enum_auto"), 1);
    Toggle(PlacedHeader("test.owner", "enum_concrete"), 1);
    const auto& shown = Browse(pages.item, 5);
    unsigned seen = 0;
    for (const auto& item : shown)
    {
        if (item.provider.field != "mode") continue;
        const auto& row = item.provider;
        assert(ProviderDisplay(row)->value == "Other choice");
        ResetProviderField(row);
        const auto face = ProviderDisplay(row);
        assert(face && face->value == "Author choice" && face->staged);
        ++seen;
    }
    assert(seen == 2);
    Apply(); panel.Tick();
    for (int tick = 0; tick < 3; ++tick) { FixturePump(); panel.Tick(); }
    assert(FixtureResetCalls(0) == 1 && FixtureResetFlags(0) == HF_PROVIDER_PRESENT && FixtureResetValue(0) == 0);
    assert(FixtureResetCalls(1) == 1 && FixtureResetFlags(1) == HF_PROVIDER_AUTO);
    std::cout << "Named author default: preview uses declared label; literal zero and opted-in AUTO callbacks differ: PASS\n";
    return 0;
}

static decltype(Transport::read) readBeforeReceipt;
static bool commitBetweenReads;

static int CheckReceiptOrdering()
{
    const auto* layoutApi = FixtureLayouts();
    auto transport = sdk.Bind(layoutApi->core, FixtureEditor(), layoutApi->core);
    readBeforeReceipt = transport.read;
    transport.read = [](void* context, const std::string& owner)
    {
        if (std::exchange(commitBetweenReads, false)) FixturePump();
        return readBeforeReceipt(context, owner);
    };
    panel.Bind(transport);
    sdk.BindLayout(layoutApi);
    PartPage pages("handling");
    assert(FixtureRegisterPlaced(pages.item.category.c_str(), pages.item.id.c_str(), "first", 0, 0, 1, ""));
    RefreshOwnership(&pages.item, BROWSE);
    StagePlaced("first", 41);
    Apply(); panel.Tick();
    commitBetweenReads = true;
    panel.Tick(); /* Poll returns Queued; gameplay completes before the same frame's owner read. */
    assert(!commitBetweenReads && FixturePlacedCalls(0) == 1);
    panel.Tick(); /* The real committed receipt is available now. */
    const auto* group = panel.FieldGroup("test.owner", "first");
    assert(group);
    const auto issues = panel.TakeApplyIssues();
    if (group->LastOutcome() != Outcome::Applied || !group->Drafts().empty() || issues.expiredDrafts || issues.refusedGroups)
    {
        std::cerr << "Committed own callback was mistaken for an external source change; expired="
                  << issues.expiredDrafts << "\n";
        return 1;
    }
    assert(std::get<uint64_t>(group->Get("limit")->configured) == 41);
    std::cout << "Commit after poll and before owner read: real receipt wins, no false stale notice: PASS\n";
    return 0;
}

extern "C" void FixtureFailPlacedSave(int);

static int CheckAcceptedWithoutSave()
{
    BindPages();
    PartPage pages("handling");
    const auto nav = pages.item.category.c_str(), page = pages.item.id.c_str();
    assert(FixtureRegisterPlaced(nav, page, "first", 0, 0, 1, ""));
    RefreshOwnership(&pages.item, BROWSE);
    StagePlaced("first", 41);
    FixtureFailPlacedSave(0);
    Apply(); panel.Tick(); FixturePump(); panel.Tick();
    const auto* group = panel.FieldGroup("test.owner", "first");
    assert(group && group->LastOutcome() == Outcome::Applied && group->LastPersistence() == Persistence::Failed);
    assert(group->Drafts().empty() && FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 41);
    ShowProviderApplyIssues();
    if (toast.find("could not be saved") == std::string::npos)
    {
        std::cerr << "Accepted-but-unsaved callback was not reported globally\n";
        return 1;
    }
    const auto first = std::exchange(toast,{});
    assert(!first.empty());
    ShowProviderApplyIssues();
    assert(toast.empty() && FixturePlacedCalls(0) == 1);
    std::cout << "Accepted edit with failed persistence: notify globally without restaging or retrying: PASS\n";
    return 0;
}

static bool NativeFooter(bool pending)
{
    if (footerButtons.size() != 3) return false;
    const auto same = [](const FooterButton& entry, const char* label, const char* id, float x, float width)
    {
        return entry.label == label && entry.id == ui::Id(id) && entry.at.x == x && entry.at.w == width &&
            entry.at.y == 811 && entry.at.h == 34;
    };
    return same(footerButtons[0], "RESET TO DEFAULTS", "reset", 1050, 196) &&
        same(footerButtons[1], "DISCARD", "discard", 930, 110) &&
        same(footerButtons[2], pending ? "APPLY  3" : "APPLY", "apply", 770, 150);
}

static int CheckNativeFooter()
{
    BindPages();
    PartPage pages("handling");
    RefreshOwnership(&pages.item, BROWSE);
    DrawFooter(800, 56);
    assert(NativeFooter(false) && "native controls before a provider is loaded");
    const auto nav = pages.item.category.c_str(), page = pages.item.id.c_str();
    assert(FixtureRegisterPlaced(nav, page, "first", 0, 0, 1, ""));
    assert(FixtureRegisterPlaced(nav, page, "second", 0, 1, 2, ""));
    RefreshOwnership(&pages.item, BROWSE);
    auto* group = panel.FieldGroup("test.owner", "first");
    assert(group);
    currentFocus = paintedProvider = {"test.owner", "first", "limit", group->Read()->id.generation};
    StagePlaced("first", 41); StagePlaced("second", 43);
    g_pending[&pages.first] = {700, false};
    footerButtons.clear();
    DrawFooter(800, 56);
    if (!NativeFooter(true))
    {
        std::cerr << "Focusing an authored field changed the standard footer controls\n";
        return 1;
    }
    assert(footerButtons[1].style == NORMAL && footerButtons[2].style == PRIMARY);
    footerButtons.clear();
    footerClick = ui::Id("discard");
    DrawFooter(800, 56);
    if (!g_pending.empty() || ProviderDraftCount() != 0 || FixturePlacedCalls(0) || FixturePlacedCalls(1))
    {
        std::cerr << "Global Discard did not clear both staging paths without writing\n";
        return 1;
    }
    StagePlaced("first", 61);
    Apply();
    StagePlaced("second", 43);
    g_pending[&pages.first] = {700, false};
    hostLocked = true;
    footerButtons.clear();
    DrawFooter(800, 56);
    assert(g_pending.size() == 1 && ProviderDraftCount() == 1 && group->LastOutcome() == Outcome::Queued);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 61 && FixturePlacedCalls(1) == 0 && stockSaves == 0);
    std::cout << "Native footer: same labels, positions, style and global Discard on an authored field: PASS\n";
    return 0;
}


static int CheckNativeFooterInput()
{
    BindPages();
    PartPage pages("handling");
    const auto nav = pages.item.category.c_str(), page = pages.item.id.c_str();
    assert(FixtureRegisterPlaced(nav, page, "first", 0, 0, 1, ""));
    assert(FixtureRegisterPlaced(nav, page, "second", 0, 1, 2, ""));
    RefreshOwnership(&pages.item, BROWSE);
    auto* group = panel.FieldGroup("test.owner", "first");
    assert(group);
    currentFocus = paintedProvider = {"test.owner", "first", "limit", group->Read()->id.generation};
    StagePlaced("second", 43);
    g_pending[&pages.first] = {700, false};
    StartProviderEdit(currentFocus);
    pressed = ImGuiKey_F9;
    assert(ProviderSettingsKeys({"6", "9"}, false));
    pressed = ImGuiKey_None;
    if (!inputIdentity || !group->Drafts().empty() || g_pending.empty())
    {
        std::cerr << "F9 applied pending changes during an open numeric edit\n";
        return 1;
    }
    pressed = ImGuiKey_Escape;
    assert(ProviderSettingsKeys({}, false) && !inputIdentity);
    pressed = ImGuiKey_None;
    assert(group->Drafts().empty() && g_pending.size() == 1 && ProviderDraftCount() == 1);
    ApplyFocusedShortcut();
    panel.Tick();
    FixturePump(); panel.Tick();
    assert(stockSaves == 1 && FixturePlacedCalls(0) == 0 && FixturePlacedCalls(1) == 1 && FixturePlacedValue(1) == 43);
    StartProviderEdit(currentFocus);
    assert(ProviderSettingsKeys({"6", "9"}, false));
    footerClick = ui::Id("apply");
    CommitProviderClick();
    DrawFooter(800, 56);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(!inputIdentity && FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 69);

    StagePlaced("first", 70);
    StartProviderEdit(currentFocus);
    assert(ProviderSettingsKeys({"-"}, false));
    CommitProviderClick();
    DrawFooter(800, 56);
    panel.Tick(); FixturePump(); panel.Tick();
    assert(inputIdentity && FixturePlacedCalls(0) == 1 && std::get<uint64_t>(group->Drafts().at("limit")) == 70);
    std::cout << "Native input priority: F9 leaves drafts alone while typing, Escape cancels, normal F9 applies globally: PASS\n";
    return 0;
}

static int CheckNativeFooterReset()
{
    BindPages();
    PartPage pages("handling");
    const auto nav = pages.item.category.c_str(), page = pages.item.id.c_str();
    assert(FixtureRegisterPlaced(nav, page, "first", 0, 0, 1, ""));
    assert(FixtureRegisterPlaced(nav, page, "second", 0, 1, 2, ""));
    RefreshOwnership(&pages.item, BROWSE);
    StagePlaced("first", 60); Apply();
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 60);
    RefreshOwnership(&pages.item, BROWSE);
    DrawFooter(800, 56);
    assert(footerButtons[0].style == DANGER && footerButtons[1].style == DISABLED && footerButtons[2].style == DISABLED);
    footerButtons.clear();
    StagePlaced("first", 70); StagePlaced("second", 99);
    fixtureSaved = {&pages.first};
    g_pending[&pages.first] = {700, false};
    g_pending[&pages.second] = {900, false};
    footerClick = ui::Id("reset");
    DrawFooter(800, 56);
    auto* first = panel.FieldGroup("test.owner", "first");
    auto* second = panel.FieldGroup("test.owner", "second");
    if (g_pending.size() != 1 || !g_pending.count(&pages.first) || !g_pending.at(&pages.first).reset ||
        stockResets || first->Drafts().size() != 1 ||
        std::get<uint64_t>(first->Drafts().at("limit")) != 42 || !second->Drafts().empty())
    {
        std::cerr << "Reset to Defaults did not drop pending edits and stage only the configured mod override\n";
        return 1;
    }
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedCalls(1) == 0);
    ApplyFocusedShortcut(); panel.Tick(); FixturePump(); panel.Tick();
    assert(stockResets == 1 && FixturePlacedCalls(0) == 2 && FixturePlacedValue(0) == 42 && FixturePlacedCalls(1) == 0);
    std::cout << "Native Reset to Defaults stages just changed provider values after dropping pending edits: PASS\n";
    return 0;
}


static void ClickGlobalReset(bool changes)
{
    footerClick = ui::Id(changes ? "revertall" : "reset");
    if (changes) DrawChanges(100, 600);
    else DrawFooter(800, 56);
    footerClick = 0;
}

static int CheckUnvisitedFooterReset(bool visitBoth, bool changes = false)
{
    BindPages();
    PartPage pages("handling");
    assert(FixtureRegisterPlaced(pages.item.category.c_str(), pages.item.id.c_str(), "first", 0, 0, 1, ""));
    assert(FixtureRegisterPlaced(pages.neighbor.category.c_str(), pages.neighbor.id.c_str(), "other", 1, 1, 1, ""));
    RefreshOwnership(&pages.item, BROWSE);
    StagePlaced("first", 60);
    assert(panel.Queue("test.owner", "first"));
    panel.Tick(); FixturePump(); panel.Tick();
    RefreshOwnership(&pages.neighbor, BROWSE);
    assert(panel.FieldGroup("test.foreign", "other")->Stage("limit", Value{uint64_t{70}}));
    assert(panel.Queue("test.foreign", "other"));
    panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 60);
    assert(FixturePlacedCalls(1) == 1 && FixturePlacedValue(1) == 70);

    // A freshly bound editor reads the saved provider values, without opening both pages.
    BindPages();
    if (visitBoth) RefreshOwnership(&pages.neighbor, BROWSE);
    RefreshOwnership(changes ? nullptr : &pages.item, changes ? CHANGES : BROWSE);
    if (changes)
    {
        assert(CanResetAll() && g_pending.empty() && ProviderDraftCount() == 0);
        ClickGlobalReset(true);
        assert(ProviderDraftCount() == 2);
        Discard();
        assert(ProviderDraftCount() == 0 && g_pending.empty() && FixturePlacedValue(0) == 60 && FixturePlacedValue(1) == 70);
    }
    fixtureSaved = {&pages.first};
    g_pending[&pages.second] = {900, false};
    ClickGlobalReset(changes);
    const auto* first = panel.FieldGroup("test.owner", "first");
    const auto* other = panel.FieldGroup("test.foreign", "other");
    if (!first || !other || first->Drafts().size() != 1 || other->Drafts().size() != 1)
    {
        std::cerr << "Global Reset staged "
                  << (first ? first->Drafts().size() : 0) + (other ? other->Drafts().size() : 0)
                  << "/2 saved provider values (" << (changes ? "no pages" : visitBoth ? "both pages" : "one page") << " visited)\n";
        return 1;
    }
    assert(g_pending.size() == 1 && g_pending.at(&pages.first).reset && stockResets == 0);
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedCalls(1) == 1);
    ApplyFocusedShortcut(); panel.Tick(); FixturePump(); FixturePump(); panel.Tick();
    if (stockResets != 1 || FixturePlacedValue(0) != 42 || FixturePlacedValue(1) != 42)
    {
        std::cerr << "Reset Apply counts/values: stock=" << stockResets << " first=" << FixturePlacedValue(0)
                  << " other=" << FixturePlacedValue(1) << "\n";
        return 1;
    }
    std::cout << "Global Reset restored both saved provider values and preserved native scope ("
              << (changes ? "no pages" : visitBoth ? "both pages" : "one page") << " visited): PASS\n";
    return 0;
}

extern "C" uint64_t FixtureRegisterLegacyReset(int);

static int CheckLegacyFooterReset(bool opened = true)
{
    BindPages();
    PartPage pages("handling");
    pages.first.component = "WeaponDataComponentData";
    assert(FixtureRegisterLegacyReset(1) && FixtureRegisterLegacyReset(0));
    if (opened)
    {
        RefreshOwnership(&pages.item, BROWSE);
        Toggle(pages.section, 1);
        const auto& shown = Browse(pages.item, 4);
        assert(std::any_of(shown.begin(), shown.end(), [](const Item& row) { return row.provider.group == "legacy_reset"; }));
    }
    assert(ProviderEntries().empty());
    RefreshOwnership(&pages.neighbor, BROWSE);
    footerClick = ui::Id("reset");
    DrawFooter(800, 56);
    const auto* shownGroup = panel.FieldGroup("test.owner", "legacy_reset");
    const auto* unplaced = panel.FieldGroup("test.owner", "unplaced_reset");
    if (!shownGroup || shownGroup->Drafts().empty())
    {
        std::cerr << "Native Reset to Defaults omitted an already displayed legacy resource field\n";
        return 1;
    }
    assert((!unplaced || unplaced->Drafts().empty()) && FixturePlacedCalls(0) == 0 && FixturePlacedCalls(1) == 0);
    assert(ChangeCount() == 1 && Changes().front().provider.field.group == "legacy_reset");
    g_view = CHANGES;
    PressEnter(ChangesKeys);
    const auto* selected = SettledSelection(pages.item, 4);
    assert(selected && selected->provider.group == "legacy_reset");
    Apply(); panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 42 && FixturePlacedCalls(1) == 0);
    FixtureUnloadAuthor();
    RefreshOwnership(&pages.item, BROWSE);
    footerButtons.clear();
    DrawFooter(800, 56);
    assert(!HasProviderResets() && footerButtons[0].style == DISABLED);
    std::cout << "Native reset recognises attached legacy fields, not unplaced or retired ones ("
              << (opened ? "visited" : "unvisited") << "): PASS\n";
    return 0;
}

static int CheckStaleFooter(bool keyboard)
{
    BindPages();
    PartPage pages("handling");
    const auto nav = pages.item.category.c_str(), page = pages.item.id.c_str();
    assert(FixtureRegisterPlaced(nav, page, "first", 0, 0, 1, ""));
    assert(FixtureRegisterPlaced(nav, page, "second", 0, 1, 2, ""));
    RefreshOwnership(&pages.item, BROWSE);
    auto* group = panel.FieldGroup("test.owner", "first");
    currentFocus = {"test.owner", "first", "limit", group->Read()->id.generation};
    StagePlaced("first", 71); StagePlaced("second", 73);
    StartProviderEdit(currentFocus);
    buffer = "-"; replaceOnType = false;
    currentFocus = {};
    pressed = keyboard ? ImGuiKey_F9 : ImGuiKey_None;
    if (!keyboard) CommitProviderClick();
    const bool consumed = ProviderSettingsKeys({}, false);
    pressed = ImGuiKey_None;
    if (keyboard && !consumed) ApplyFocusedShortcut();
    if (!keyboard) { footerClick = ui::Id("apply"); DrawFooter(800, 56); }
    panel.Tick(); FixturePump(); panel.Tick();
    if (FixturePlacedCalls(0) || group->Drafts().empty())
    {
        std::cerr << "Stale edit leaked its previous draft after native frame input routing\n";
        return 1;
    }
    assert(FixturePlacedCalls(1) == 1 && FixturePlacedValue(1) == 73);
    ++g_frame;
    ApplyFocusedShortcut(); panel.Tick(); FixturePump(); panel.Tick();
    assert(FixturePlacedCalls(0) == 1 && FixturePlacedValue(0) == 71);
    std::cout << (keyboard ? "F9" : "Mouse Apply") << " after stale focus preserves that draft and applies independent edits: PASS\n";
    return 0;
}
