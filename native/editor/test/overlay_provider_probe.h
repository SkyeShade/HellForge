#pragma once

#define HF_OVERLAY_PROVIDER_PAGE "weapons/Provider fixture"

#ifdef __cplusplus
/* Included by the Windows overlay test after its window/input and screenshot helpers. */
struct OverlayProviderProbe
{
    using Start = const HfApi* (*)(const HfApi*, HfMod**);
    using Step = void (*)(void);
    using Read = void (*)(unsigned*, unsigned*, unsigned*);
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
        return start && tick && retire && read;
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
    check(g_lives == writes && read(1, 1), "authored Apply did not send exactly the toggle without the staged stock value");
    key(VK_UP); key(VK_UP); key(VK_F9); settle();
    check(g_lives == writes + 1 && g_lastLive == 650 && read(1, 1), "native Apply did not save only the staged native value");

    key(VK_TAB); key(VK_TAB); key(VK_DOWN); settle(); /* neighboring object with no provider */
    key(VK_TAB); key(VK_DOWN); key(VK_RIGHT); key(VK_DOWN); key(VK_RETURN); key(VK_F9); settle();
    check(g_lives == writes + 1 && read(1, 1), "provider rows leaked onto the neighbor page");

    key(VK_TAB); key(VK_TAB); key(VK_UP); settle(); /* back to the target; its authored header is still open */
    key(VK_TAB); key(VK_DOWN); key(VK_DOWN); key(VK_RETURN); /* stage the toggle back off */
    probe.retire(); settle(); key(VK_F9); settle();
    check(g_lives == writes + 1 && read(1, 1), "a draft survived owner retirement and reached Apply");
    if (!failures) puts("PASS provider overlay: attested registry, F8 custom field, scoped Apply, neighbor isolation, retirement");
    return failures;
}
#endif
