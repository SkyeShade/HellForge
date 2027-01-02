#pragma once

#define HF_OVERLAY_PROVIDER_PAGE "weapons/Provider fixture"
#define HF_OVERLAY_PROVIDER_OWNER "overlay.author"

#ifdef __cplusplus
/* Included by the Windows overlay test after its window/input and screenshot helpers. */
struct OverlayProviderProbe
{
    using Start = const HfApi* (*)(const HfApi*, HfMod**);
    using Step = void (*)(void);
    using Read = void (*)(unsigned*, unsigned*, unsigned*);
    using ReadAmount = void (*)(unsigned*, unsigned*, uint64_t*);
    using ReadWide = void (*)(unsigned*, unsigned*);
    ReadAmount readAmount = nullptr;
    ReadWide readWide = nullptr;
    Start start = nullptr;
    Step tick = nullptr, retire = nullptr;
    Read read = nullptr;

    bool Load(const char* path)
    {
        HMODULE fixture = LoadLibraryA(path);
        if (!fixture || GetModuleHandleW(L"hellforge_modloader.dll") != fixture) return false;
        start = (Start)(void*)GetProcAddress(fixture, "hf_overlay_provider_start");
        tick = (Step)(void*)GetProcAddress(fixture, "hf_overlay_provider_tick");
        retire = (Step)(void*)GetProcAddress(fixture, "hf_overlay_provider_retire");
        read = (Read)(void*)GetProcAddress(fixture, "hf_overlay_provider_read");
        readAmount = (ReadAmount)(void*)GetProcAddress(fixture, "hf_overlay_provider_read_amount");
        readWide = (ReadWide)(void*)GetProcAddress(fixture, "hf_overlay_provider_read_wide");
        return start && tick && retire && read && readAmount && readWide;
    }
};

/* A deterministic Browse page with one ordinary editable row, followed by the actual authored group, and an
 * unrelated object with no fields. The two generic overlay passes still use the full generated catalogue. */
static bool WriteProviderCatalogue(const char* folder)
{
    char index[MAX_PATH], category[MAX_PATH];
    snprintf(index, sizeof index, "%s\\editor-catalog.json", folder);
    snprintf(category, sizeof category, "%s\\editor-catalog-primary.json", folder);
    const auto write = [](const char* path, const char* data) {
        FILE* file = fopen(path, "wb");
        if (!file) return false;
        bool good = fputs(data, file) >= 0;
        return fclose(file) == 0 && good;
    };
    return write(index,
        "{\"format\":2,\"build\":\"25480438\",\"schema\":\"overlay-probe\","
        "\"categories\":[{\"id\":\"primary\",\"label\":\"Primary\",\"group\":\"WEAPONS\"}],"
        "\"files\":[\"editor-catalog-primary.json\"]}") &&
        write(category,
        "{\"format\":2,\"build\":\"25480438\",\"schema\":\"overlay-probe\",\"objects\":["
        "{\"id\":\"" HF_OVERLAY_PROVIDER_PAGE "\",\"name\":\"Provider fixture\",\"category\":\"primary\",\"page\":["
        "{\"key\":\"c|stock\",\"title\":\"Stock\",\"plain\":true,\"flat\":true,\"subs\":["
        "{\"key\":\"c|stock|row\",\"rows\":[{\"cat\":\"weapons\",\"target\":\"Provider fixture\","
        "\"key\":\"attack.primary.fire_rate\",\"label\":\"Stock fire rate\",\"type\":\"u32\","
        "\"component\":\"WeaponDataComponentData\",\"ref\":\"8\",\"offset\":8,"
        "\"applies\":\"respawn\",\"verified\":true,\"min\":1,\"max\":10000}]}]}]},"
        "{\"id\":\"weapons/Neighbor fixture\",\"name\":\"Neighbor fixture\",\"category\":\"primary\","
        "\"detail\":\"No provider on this page\"}]}");
}

static int EmptyOverlayContent(HfMod*, uint32_t, HfContent*) { return 0; }

static int ProviderOverlayMods(HfMod*, uint32_t index, HfModInfo* out)
{
    if (index != 0) return 0;
    *out = {sizeof *out, HF_MOD_CODE, HF_OVERLAY_PROVIDER_OWNER, "", "", 1};
    return 1;
}

template<class Frames>
static int CheckProviderOverlay(const OverlayProviderProbe& probe, HWND window, UINT width, UINT height,
                                const char* screenshot, Frames frames)
{
    int failures = 0;
    auto check = [&](bool ok, const char* reason) { if (!ok) { printf("FAIL provider overlay: %s\n", reason); failures++; } };
    const auto key = [&](WPARAM code) { Key(window, code); frames(4); };
    const auto settle = [&]() {
        const ULONGLONG start = GetTickCount64();
        do { frames(1); } while (GetTickCount64() - start < 350);
    };
    auto read = [&](unsigned expectedCalls, unsigned expectedValue) {
        unsigned calls = 0, bad = 0, value = 0;
        probe.read(&calls, &bad, &value);
        return calls == expectedCalls && bad == 0 && value == expectedValue;
    };

    auto readAmount = [&](unsigned expected, unsigned expectedFlags, uint64_t expectedValue) {
        unsigned calls = 0, flags = 0;
        uint64_t value = 0;
        probe.readAmount(&calls, &flags, &value);
        return calls == expected && flags == expectedFlags && value == expectedValue;
    };
    auto readWide = [&](unsigned expectedCalls, unsigned expectedValue) {
        unsigned calls = 0, value = 0;
        probe.readWide(&calls, &value);
        return calls == expectedCalls && value == expectedValue;
    };
    auto footer = [&](float x) {
        const float unit = (float)height / 1080.0f;
        const float left = floorf(((float)width / unit - 1260) / 2 + 0.5f);
        const float y = (1080 - 930) / 2.0f + 930 - 28;
        LPARAM at = MAKELPARAM((int)((left + x) * unit), (int)(y * unit));
        SendMessageW(window, WM_MOUSEMOVE, 0, at); frames(3);
        SendMessageW(window, WM_LBUTTONDOWN, MK_LBUTTON, at); frames(2);
        SendMessageW(window, WM_LBUTTONUP, 0, at); frames(4);
    };

    check(g_drawing > 0, "the real editor did not render");
    settle();
    key(VK_TAB); key(VK_TAB); /* categories -> objects -> fields, ordinary stock row */
    const int writes = g_lives;
    Type(window, "650"); frames(4); key(VK_RETURN);
    check(g_lives == writes && read(0, 0), "typing a staged native value wrote it early");
    key(VK_DOWN); key(VK_RIGHT); key(VK_DOWN); /* open the appended authored group, select its checkbox */
    key(VK_RETURN);
    check(g_lives == writes && read(0, 0), "toggling the authored field wrote before Apply");
    Screenshot(screenshot, width, height);
    key(VK_F9); settle();
    check(g_lives == writes + 1 && g_lastLive == 650 && read(1, 1),
        "the same F9 did not apply both the staged stock value and the mod toggle");
    key(VK_DOWN); key(VK_RETURN); Type(window, "12"); frames(4); key(VK_RETURN);
    key(VK_RETURN); Type(window, "9007199254740994"); frames(4);
    footer(845); settle();
    check(readAmount(0, 0, 0), "invalid active text submitted the previous draft");
    key(VK_ESCAPE); key(VK_RETURN); Type(window, "9007199254740993"); frames(4);
    footer(845); settle();
    check(readAmount(1, HF_PROVIDER_PRESENT, 9007199254740993ULL), "mouse Apply sent a stale or rounded numeric draft");
    key(VK_RETURN); Type(window, "0"); frames(4); key(VK_F9); settle();
    check(readAmount(1, HF_PROVIDER_PRESENT, 9007199254740993ULL), "F9 applied during an active numeric edit");
    key(VK_RETURN); key(VK_F9); settle();
    check(readAmount(2, HF_PROVIDER_PRESENT, 0), "F9 did not submit the staged explicit zero");
    key(VK_RETURN); key(VK_BACK); key(VK_F9); settle();
    check(readAmount(2, HF_PROVIDER_PRESENT, 0), "erasing the input applied a value or a reset");
    key(VK_ESCAPE); key(VK_DELETE); key(VK_F9); settle();
    check(readAmount(3, HF_PROVIDER_AUTO, 0), "explicit reset did not retain the loader's reset protocol");
    key(VK_UP); key(VK_DELETE); key(VK_F9); settle();
    check(read(2, 0), "mod reset without AUTO did not send the concrete author default");
    key(VK_UP); key(VK_UP);
    Type(window, "640"); frames(4); key(VK_RETURN); key(VK_F9); settle();
    check(g_lives == writes + 2 && g_lastLive == 640 && read(2, 0), "stock-only F9 did not save just the second stock value");
    check(readWide(0, 0), "Browse changed the untargeted mod setting");

    for (int i = 0; i < 3; ++i) key(VK_F6); /* Browse to Mods. The settings row sorts before the item. */
    settle(); key(VK_RETURN);
    check(readWide(0, 0), "staging the mod-wide toggle wrote before Apply");
    key(VK_F9); settle();
    check(readWide(1, 1) && read(2, 0) && g_lives == writes + 2,
        "Mods Apply did not change only the untargeted setting");
    for (int i = 0; i < 4; ++i) key(VK_F6); /* Mods back to Browse. */
    settle();

    key(VK_TAB); key(VK_TAB); key(VK_DOWN); settle(); /* neighboring object with no provider */
    key(VK_TAB); key(VK_DOWN); key(VK_RIGHT); key(VK_DOWN); key(VK_RETURN); key(VK_F9); settle();
    check(g_lives == writes + 2 && read(2, 0), "provider rows leaked onto the neighbor page");

    key(VK_TAB); key(VK_TAB); key(VK_UP); settle(); /* back to the target; its authored header is still open */
    key(VK_TAB); key(VK_DOWN); key(VK_DOWN); key(VK_RETURN); /* stage the toggle again */
    probe.retire(); settle(); key(VK_F9); settle();
    check(g_lives == writes + 2 && read(2, 0), "a draft survived owner retirement and reached Apply");
    if (!failures) puts("PASS provider overlay: attested registry, Browse and Mods settings, combined Apply, defaults, neighbor isolation, retirement");
    return failures;
}
#endif
