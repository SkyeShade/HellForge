#pragma once

static const char* g_statusOverlay;
static uint32_t g_statusSource, g_statusKind, g_statusSlot;
static int g_statusWrites;
static float g_statusStrength;
static HfStatusSlotChoice g_selectedSlot;
static unsigned g_statusReads, g_statusPrepares, g_statusCancels;
static bool g_statusTrace;
static char g_statusValue[192];
struct PreparedOverlayStatus
{
    HfStatusBindingTarget key;
    bool active, clear;
    char name[192];
    float strength;
    HfStatusSlotChoice choice;
};
static PreparedOverlayStatus g_statusPending;

static bool StatusOverlayReady() { return g_statusOverlay && strcmp(g_statusOverlay, "dormant"); }
static bool StatusOverlaySwapped() { return g_statusOverlay && !strcmp(g_statusOverlay, "swapped"); }
static bool StatusOverlayJoined() { return g_statusOverlay && !strcmp(g_statusOverlay, "joined"); }

static int StatusOverlayContent(HfMod*, uint32_t index, HfContent* out)
{
    if (index > 1) return 0;
    HfContent c = {};
    c.size = sizeof c;
    c.kind = HF_KIND_CUSTOM_STATUS;
    c.id = 11 + index;
    c.mod = index ? "fixture.beta" : "fixture.alpha";
    c.name = index ? "fixture.beta:ward" : "fixture.alpha:ward";
    c.title = StatusOverlayJoined() && index ? "Amber Mark" : "Ward";
    *out = c;
    return 1;
}

static int StatusOverlayGet(HfMod*, const HfStatusBindingTarget* key, HfStatusBindingValue* out)
{
    ++g_statusReads;
    const uint32_t route=StatusOverlayJoined() ? HF_STATUS_BIND_SPLASH : HF_STATUS_BIND_NATIVE_AREA;
    if (key->slot != 0 || key->source != (StatusOverlaySwapped() ? 20u : 19u) || key->kind != route) return 1;
    if (!StatusOverlayReady()) return 1;
    out->flags |= HF_STATUS_BIND_READY;
    out->source_generation = 31;
    if (key->kind == g_statusKind && key->source == g_statusSource && strcmp(g_statusValue, "(reset)"))
    {
        out->flags |= HF_STATUS_BIND_OVERRIDDEN;
        snprintf(out->current, sizeof out->current, "%s", g_statusValue);
        out->current_strength = g_statusStrength;
    }
    return 1;
}

static int StatusOverlayLegacy(HfMod*, const HfStatusBindingTarget*, const char*, float, uint32_t)
{
    g_lives += 100; /* catches any editor bypass of receipt preparation */
    return 0;
}

static uint64_t StatusOverlayPrepare(HfMod*, const HfStatusBindingTarget* key, const char* name, float strength,
    uint64_t generation, uint32_t definition)
{
    const uint32_t expected = name && *name ? (!strcmp(name, "fixture.alpha:ward") ? 11u : 12u) : 0u;
    ++g_statusPrepares;
    const bool allowed = !g_statusPending.active && StatusOverlayReady() && generation == 31 && definition == expected &&
        (!name || !*name || strength == 1 || (StatusOverlayJoined() && strength == 2.5f));
    if (g_statusTrace)
        printf("  status prepare: kind=%u source=%llu slot=%u name=%s definition=%u generation=%llu strength=%g allowed=%d\n",
            key->kind, (unsigned long long)key->source, key->slot, name ? name : "(reset)", definition,
            (unsigned long long)generation, strength, (int)allowed);
    if (!allowed) return 0;
    g_statusPending.choice = {};
    g_statusPending.key = *key;
    g_statusPending.active = true;
    g_statusPending.clear = !name;
    g_statusPending.strength = strength;
    snprintf(g_statusPending.name, sizeof g_statusPending.name, "%s", name ? name : "");
    return 11;
}

static uint32_t StatusOverlayFinish(HfMod*, uint64_t receipt, int prepared)
{
    if (!g_statusPending.active || receipt != 11) return HF_STATUS_SAVE_INVALID;
    g_statusPending.active = false;
    const auto& key = g_statusPending.key;
    if (g_statusTrace)
        printf("  status finish: promote=%d kind=%u source=%llu slot=%u name=%s\n",
            prepared, key.kind, (unsigned long long)key.source, key.slot, g_statusPending.clear ? "(reset)" : g_statusPending.name);
    if (!prepared) { ++g_statusCancels; return HF_STATUS_SAVE_CANCELLED; }
    g_statusSource = (uint32_t)key.source;
    g_statusKind = key.kind;
    g_statusSlot = key.slot;
    snprintf(g_statusValue, sizeof g_statusValue, "%s", g_statusPending.clear ? "(reset)" : g_statusPending.name);
    g_statusStrength = g_statusPending.strength;
    g_selectedSlot = g_statusPending.choice;
    g_statusWrites++;
    return HF_STATUS_SAVE_COMMITTED;
}

static int StatusOverlayGetSlot(HfMod* mod, const HfStatusBindingTarget* key, HfStatusSlotValue* out)
{
    HfStatusBindingValue binding{};
    binding.size = sizeof binding;
    if (!StatusOverlayGet(mod, key, &binding)) return 0;
    out->flags = binding.flags;
    out->source_generation = binding.source_generation;
    const uint32_t base=key->kind==HF_STATUS_BIND_NATIVE_AREA ? HF_STATUS_SLOT_EMPTY : HF_STATUS_SLOT_INHERIT;
    out->base = {sizeof(HfStatusSlotChoice), base, 0, 0, 0, {}};
    out->current = (out->flags & HF_STATUS_BIND_OVERRIDDEN) && g_selectedSlot.size ? g_selectedSlot : out->base;
    return 1;
}

static uint64_t StatusOverlayPrepareSlot(HfMod* mod, const HfStatusBindingTarget* key, const HfStatusSlotChoice* choice,
    uint64_t generation, uint32_t definition, uint32_t)
{
    const uint64_t receipt = StatusOverlayPrepare(mod, key, choice->kind == HF_STATUS_SLOT_INHERIT ? nullptr :
        choice->name, choice->strength, generation, definition);
    if (receipt) g_statusPending.choice = *choice;
    return receipt;
}

static int StatusOverlayLive(HfMod*, HfRef, const HfField* field, HfLiveValue* out)
{
    *out = {};
    out->now.type = out->base.type = field->type;
    if (!strcmp(field->component, "ProjectileSettings") && field->offset == 144)
    {
        out->base.number = 19;
        out->now.number = StatusOverlaySwapped() ? 20 : 19;
    }
    else if (!strcmp(field->component, "ExplosionSettings") && field->offset == 4)
        out->base.number = out->now.number = 7;
    else if (!strcmp(field->component, "DamageInfo") && field->offset == 44)
        out->base.number = out->now.number = 11;
    else if (!strcmp(field->component, "DamageInfo") && field->offset == 48)
        out->base.number = out->now.number = 1;
    return HF_APPLIES_NOW;
}

static bool WriteStatusOverlayCatalogue(const char* folder)
{
    auto write = [&](const char* name, const char* data) {
        char path[MAX_PATH];
        snprintf(path, sizeof path, "%s\\%s", folder, name);
        FILE* file = fopen(path, "wb");
        if (!file) return false;
        const bool good = fputs(data, file) >= 0;
        return fclose(file) == 0 && good;
    };
    return write("editor-catalog.json",
        R"({"format":2,"build":"25480438","schema":"status-overlay","categories":[{"id":"primary","label":"Primary","group":"WEAPONS"}],"references":{"explosion":[{"value":19,"label":"Default"},{"value":20,"label":"Swapped"}],"status":[{"value":11,"label":"Stock ward"}]},"files":["editor-catalog-primary.json","editor-catalog-damage.json"]})") &&
        write("editor-catalog-primary.json",
        R"({"format":2,"build":"25480438","schema":"status-overlay","objects":[{"id":"weapons/Status fixture","name":"Status fixture","category":"primary","page":[{"key":"c|payload","title":"Payload","plain":true,"flat":true,"subs":[{"key":"c|payload|row","rows":[{"cat":"weapons","target":"Status fixture","key":"terminal.impact.explosion","label":"Impact payload","type":"u32","pick":"explosion","component":"ProjectileSettings","ref":"19","offset":144,"applies":"now","verified":true}]}]}]}]})") &&
        write("editor-catalog-damage.json",
        R"({"format":2,"build":"25480438","schema":"status-overlay","objects":[{"id":"damage/7","name":"Shared damage","category":"damage","page":[{"key":"c|damage","title":"Damage","flat":true,"subs":[{"key":"c|damage|rows","rows":[{"cat":"damage","target":"7","key":"damage","label":"Damage","type":"i32","component":"DamageInfo","ref":"7","offset":4,"shared":true},{"cat":"damage","target":"7","key":"status_1_type","label":"Status 1","type":"u32","pick":"status","slot":1,"component":"DamageInfo","ref":"7","offset":44,"applies":"now","shared":true},{"cat":"damage","target":"7","key":"status_1_strength","label":"Status 1 strength","type":"f32","slot":1,"component":"DamageInfo","ref":"7","offset":48,"applies":"now","shared":true}]}]}]}]})");
}

template<class KeyPress, class TextInput, class Frames, class Trace>
static int CheckJoinedStatusOverlay(HWND window, KeyPress key, TextInput type, Frames frames, Trace trace)
{
    key(VK_RETURN); type("Amber Mark"); key(VK_RETURN);
    trace("amber-staged");
    if (g_statusWrites || g_lives)
    { puts("FAIL joined status overlay: choosing Amber Mark wrote before Apply"); return 1; }
    key(VK_DOWN); type("2.5"); key(VK_RETURN);
    trace("strength-staged");
    key(VK_F9);
    trace("joined-applied");
    if (g_statusWrites != 1 || g_statusKind != HF_STATUS_BIND_SPLASH || g_statusSource != 19 || g_statusSlot != 0 ||
        strcmp(g_statusValue, "fixture.beta:ward") || g_statusStrength != 2.5f ||
        g_selectedSlot.kind != HF_STATUS_SLOT_CUSTOM || g_lives)
    { puts("FAIL joined status overlay: next row did not set only Amber Mark strength"); return 1; }
    RECT client{};
    if (!GetClientRect(window, &client))
    { puts("FAIL joined status overlay: cannot read the preset window size"); return 1; }
    auto click = OverlayItemPresetClick(window, client.right, client.bottom, frames);
    auto openPreset = [&]() { click(1168, 102); frames(2); };
    const int snapshots = CountOverlayItemSnapshots('q');
    openPreset(); type("Amber preset"); click(955, 364); frames(4);
    if (CountOverlayItemSnapshots('q') != snapshots + 1 || g_statusWrites != 1 || g_lives)
    { puts("FAIL joined status overlay: SAVE did not capture the typed-only Amber snapshot"); return 1; }
    key(VK_ESCAPE);
    key(VK_UP); key(VK_RETURN); type("Stock ward"); key(VK_RETURN); key(VK_F9);
    trace("joined-stock");
    if (g_statusWrites != 2 || g_selectedSlot.kind != HF_STATUS_SLOT_STOCK || g_selectedSlot.stock_id != 11 ||
        *g_statusValue || g_lives)
    { puts("FAIL joined status overlay: choosing Stock did not replace Amber Mark"); return 1; }
    openPreset(); click(975, 192); type("Amber preset"); key(VK_DOWN); key(VK_RETURN);
    trace("preset-recalled");
    if (g_statusWrites != 3 || g_statusKind != HF_STATUS_BIND_SPLASH || g_statusSource != 19 || g_statusSlot != 0 ||
        strcmp(g_statusValue, "fixture.beta:ward") || g_statusStrength != 2.5f ||
        g_selectedSlot.kind != HF_STATUS_SLOT_CUSTOM || g_lives)
    { puts("FAIL joined status overlay: item preset did not restore Amber/2.5 on the exact Splash slot"); return 1; }
    key(VK_ESCAPE);
    key(VK_RETURN); type("Empty"); key(VK_RETURN); key(VK_F9);
    trace("joined-cleared");
    if (g_statusWrites != 4 || g_selectedSlot.kind != HF_STATUS_SLOT_EMPTY || *g_statusValue || g_statusStrength != 0 || g_lives)
    { puts("FAIL joined status overlay: Empty did not clear the source slot without writing shared damage"); return 1; }
    puts("PASS status overlay: Custom, Stock, preset recall and Empty each replaced the one choice with no shared stock writes");
    return 0;
}

template<class Frames, class Snapshot>
static int CheckCustomStatusOverlay(HWND window, Frames frames, Snapshot snapshot)
{
    int failed = 0;
    const auto check = [&](bool ok, const char* reason) { if (!ok) { printf("FAIL status overlay: %s\n", reason); failed++; } };
    const auto key = [&](WPARAM code) { Key(window, code); frames(4); };
    const auto trace = [&](const char* label) {
        if (!g_statusTrace) return;
        printf("  status %s: reads=%u prepares=%u cancels=%u commits=%d stock writes=%d last=(%u,%u,%u,%s)\n",
            label, g_statusReads, g_statusPrepares, g_statusCancels, g_statusWrites, g_lives,
            g_statusKind, g_statusSource, g_statusSlot, g_statusValue);
        snapshot(label);
    };
    const auto choose = [&](const char* owner, const char* label) {
        key(VK_RETURN);
        Type(window, owner); frames(4);
        trace(label);
        key(VK_RETURN);
    };
    key(VK_TAB); key(VK_TAB);
    if (StatusOverlaySwapped()) key(VK_DOWN); /* existing linked damage follows a swapped payload */
    key(VK_DOWN); /* first contextual option, if a native route exists */
    trace("focused");
    if (StatusOverlayJoined()) return CheckJoinedStatusOverlay(window, key, [&](const char* text) { Type(window, text); frames(4); }, frames, trace);
    if (!StatusOverlayReady())
    {
        choose("fixture.beta", "dormant-filter"); key(VK_F9);
        check(g_statusWrites == 0 && g_lives == 0, "dormant adapter exposed an actionable custom row");
        if (!failed) puts("PASS status overlay: dormant preserves the normal payload picker");
        return failed;
    }
    choose("fixture.beta", "first-filter");
    check(g_statusWrites == 0 && g_lives == 0, "selection applied before F9");
    key(VK_DELETE); key(VK_F9);
    trace("discarded");
    check(g_statusWrites == 0, "undo did not drop the pending selection");
    choose("fixture.beta", "second-filter"); key(VK_F9);
    trace("applied");
    check(g_statusWrites == 1 && g_statusKind == HF_STATUS_BIND_NATIVE_AREA && g_statusSlot == 0 &&
        g_statusSource == (StatusOverlaySwapped() ? 20u : 19u) && !strcmp(g_statusValue, "fixture.beta:ward") && g_lives == 0,
        "area did not apply only its current payload's qualified selection, or wrote to shared damage");
    key(VK_DELETE); key(VK_F9);
    trace("reset");
    check(g_statusWrites == 2 && !strcmp(g_statusValue, "(reset)"), "the area status did not reset to author defaults");
    if (!failed) puts("PASS status overlay: keyboard, scoped native lingering area and reset");
    return failed;
}
