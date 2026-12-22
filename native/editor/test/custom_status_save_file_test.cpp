#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <cstdio>
#include "../json.h"

static bool Check(bool ok, const char* message)
{
    if (!ok) std::fprintf(stderr, "FAIL prepared editor settings: %s\n", message);
    return ok;
}

static std::string Read(const std::wstring& path)
{
    std::string result;
    return hfjson::ReadFile(path, &result) ? result : "<missing>";
}

static bool BlockRename(const std::wstring& target)
{
    hfjson::PreparedWrite pending;
    if (!Check(pending.Stage(target, "candidate\n"), "stage writes only the ignored temporary file")) return false;
    bool ok = Check(Read(target) == "old bytes\n", "the old settings are untouched before promotion");
    HANDLE held = CreateFileW(target.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (!Check(held != INVALID_HANDLE_VALUE, "hold the actual settings file without share-delete")) return false;
    ok &= Check(!pending.Promote(), "the file system refuses replacing the held destination");
    CloseHandle(held);
    ok &= Check(!pending.Promote() && Read(target) == "old bytes\n", "a rejected promotion is single use and preserves exact old bytes");
    return ok;
}

int main()
{
    wchar_t temp[MAX_PATH];
    const DWORD length = GetTempPathW(MAX_PATH, temp);
    if (!length || length >= MAX_PATH) return 1;
    const std::wstring directory = std::wstring(temp) + L"hellforge-status-save-test-" + std::to_wstring(GetCurrentProcessId());
    if (!Check(CreateDirectoryW(directory.c_str(), nullptr) != 0, "create only a new temporary fixture directory")) return 1;
    const std::wstring target = directory + L"\\editor-settings.json";
    bool ok = Check(hfjson::WriteAtomically(target, "old bytes\n"), "seed the real destination");
    {
        hfjson::PreparedWrite pending;
        ok &= Check(pending.Stage(target, "abandoned bytes\n"), "stage a candidate for cancellation");
    }
    ok &= Check(Read(target) == "old bytes\n", "an abandoned staged candidate does not become the saved value");
    ok &= BlockRename(target);
    hfjson::PreparedWrite committed;
    ok &= Check(committed.Stage(target, "new bytes\n") && committed.Promote() && !committed.Promote() &&
        Read(target) == "new bytes\n", "an affirmed candidate replaces the whole file once");
    ok &= Check(DeleteFileW(target.c_str()) && RemoveDirectoryW(directory.c_str()), "delete the fixture and verify there are no abandoned temp files");
    return ok ? 0 : 1;
}
