/* The editor's presets (app_presets.cpp, included for its own functions) and its staging, with a small catalogue and a
 * stand-in SDK: one value on several pages, exported from each and imported again, and a saved value the game does not
 * hold. Usage: preset_test.exe <empty folder of its own> */
#include "../app_presets.cpp"

using namespace editorapp;

static int g_failures;
static std::map<uint32_t, double> g_game; /* what set_live put in the game, by offset; every base is 10 */
static void Check(bool ok, const char* what) { printf("%s %s\n", ok ? "  ok  " : "  FAIL", what); if (!ok) g_failures++; }

static void Log(HfMod*, const char*, ...) {}
static const char* ModId(HfMod*) { return "test"; }
static const char* Build(void) { return "1"; }
static void Session(HfMod*, HfSession* out) { *out = HfSession{}; out->role = HF_SESSION_SOLO; }
static uint32_t StatsSource(HfMod*) { return HF_STATS_HOST; }
static int SetLive(HfMod*, HfRef, const HfField* field, const HfValue* value, uint32_t)
{
    if (value != nullptr) g_game[field->offset] = value->number; else g_game.erase(field->offset);
    return HF_APPLIES_NOW;
}
static int GetLive(HfMod*, HfRef, const HfField* field, HfLiveValue* out)
{
    auto set = g_game.find(field->offset);
    out->now = HfValue{field->type, set != g_game.end() ? set->second : 10, 0};
    out->base = HfValue{field->type, 10, 0};
    out->mod = nullptr;
    return 1;
}

/* A page's row on the bytes at offset; name is its key in HD2R Editor, "" for none. */
static std::string PageRow(const char* key, int offset, const char* name, int most)
{
    const std::string at = std::to_string(offset);
    return std::string("{\"label\":\"") + key + "\",\"cat\":\"weapons\",\"target\":\"Gun\",\"key\":\"" + key + "\",\"component\":\"TestSettings\",\"ref\":\"1\","
        "\"offset\":" + at + ",\"type\":\"f32\",\"min\":0,\"max\":" + std::to_string(most) + ",\"applies\":\"now\",\"link\":\"at" + at + "\",\"hd2r\":[" +
        (*name ? std::string("\"") + name + "\"" : "") + "]}";
}

static const Row* Page(const char* key) { return g_catalog.Entry("weapons", "Gun", key); }
static double SavedOn(const char* key) { double v; return localstats::Get("weapons", "Gun", key, &v) ? v : -1; }

static void Clean()
{
    for (const Row* row : SavedRows()) StageReset(row);
    Apply();
    Discard();
}

static std::wstring g_file;

/* The saved changes exported: the file's text. */
static std::string Exported()
{
    std::string text;
    if (WritePreset(g_file, "t") < 0 || !hfjson::ReadFile(g_file, &text)) return "";
    return text;
}

static void Import(const std::string& key, int value)
{
    hfjson::WriteAtomically(g_file, "{\"format\":\"hd2r-editor-preset\",\"version\":1,\"name\":\"t\",\"fields\":[{\"key\":\"" + key + "\",\"value\":" + std::to_string(value) + "}]}");
    PresetFile file;
    file.path = g_file;
    ImportPreset(file);
    Apply();
}

static void TestOneName()
{
    for (const char* page : {"plain", "second", "wide", "own", "enemy"})
    {
        Clean();
        Stage(Page(page), 7);
        Apply();
        std::string text = Exported();
        Check(text.find("\"pw|gun|plain\"") != std::string::npos && text.find("pw|gun|second") == std::string::npos && text.find("\"en|") == std::string::npos &&
            text.find("\"hf|") == std::string::npos, "a field's name is the same from each page, and one HD2R Editor knows");
    }
}

/* wide shares its key with a page of a narrower range, own has none of HD2R Editor's. */
static void TestWideRange()
{
    PresetFile file;
    file.path = g_file;
    for (const char* page : {"wide", "own"})
    {
        Clean();
        Stage(Page(page), 5000);
        Apply();
        std::string text = Exported();
        Check(g_game[4] == 5000 && text.find("5000") != std::string::npos, "a value typed on a page with a wider range is exported");
        Clean();
        hfjson::WriteAtomically(g_file, text);
        ImportPreset(file);
        Apply();
        Check(g_game[4] == 5000, "and comes back from the file");
    }
    Import("pw|gun|second", 8);
    Check(g_game[4] == 8, "a file with another of its names is still read");
    Import("pw|gun|plain", 9500);
    Check(g_game[4] == 8, "a value no page allows is refused");
}

/* The game went back to its own value by itself, with another one saved. */
static void TestGameDiffers()
{
    Clean();
    Stage(Page("alone"), 20);
    Apply();
    g_game.erase(0);
    Sleep(450); /* a value read from the game is kept for 400 ms */
    Stage(Page("alone"), 10);
    Apply();
    Check(SavedOn("alone") == -1, "the game's own value replaces the saved one, though the game shows it already");
}

int main(int argc, char** argv)
{
    std::string folder = argc > 1 ? argv[1] : ".";
    std::wstring wide = hfjson::Wide(folder);
    g_file = wide + L"\\presets\\t.hd2rpreset.json";
    hfjson::WriteAtomically(wide + L"\\editor-catalog.json", "{\"format\":2,\"build\":\"1\",\"schema\":\"s\",\"categories\":[{\"id\":\"weapons\",\"label\":\"Weapons\"}],\"files\":[\"w.json\"]}");
    hfjson::WriteAtomically(wide + L"\\w.json", "{\"format\":2,\"build\":\"1\",\"schema\":\"s\",\"objects\":[{\"id\":\"gun\",\"name\":\"Gun\",\"category\":\"weapons\",\"page\":[{\"title\":\"T\",\"key\":\"t\","
        "\"subs\":[{\"title\":\"S\",\"key\":\"s\",\"rows\":[" + PageRow("alone", 0, "pw|gun|alone", 1000) + "," + PageRow("second", 4, "pw|gun|second", 1000) + "," +
        PageRow("plain", 4, "pw|gun|plain", 1000) + "," + PageRow("wide", 4, "pw|gun|plain", 9000) + "," + PageRow("own", 4, "", 9000) + "," + PageRow("enemy", 4, "en|bug|enemy", 1000) + "]}]}]}]}");
    HfApi api{};
    api.size = sizeof api;
    api.log = Log; api.build_id = Build; api.mod_id = ModId; api.session = Session; api.stats_source = StatsSource;
    api.set_live = SetLive; api.get_live = GetLive;
    CreateDirectoryW((wide + L"\\mods").c_str(), nullptr);
    CreateDirectoryW((wide + L"\\presets").c_str(), nullptr);
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    Init(Host{&api, nullptr, folder, folder + "\\mods", [] {}, [](int) {}, [](bool) {}});
    ui::BuildFonts(1);
    unsigned char* pixels;
    int width, height;
    ImGui::GetIO().Fonts->GetTexDataAsRGBA32(&pixels, &width, &height);
    Check(g_catalogOk && Page("own") != nullptr, "the editor is up");
    TestOneName();
    TestWideRange();
    TestGameDiffers();
    printf("%d failure(s)\n", g_failures);
    return g_failures != 0;
}
