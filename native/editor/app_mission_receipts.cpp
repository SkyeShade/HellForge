// Per-session mission receipts shared by the countdown editor and debrief.
#include "app_internal.h"
#include "operation_status.h"

namespace editorapp
{
std::wstring MissionReceiptDirectory()
{
    wchar_t path[MAX_PATH];
    const DWORD length = GetEnvironmentVariableW(L"HELLFORGE_MISSION_RECEIPT_DIR", path, MAX_PATH);
    if (length >= MAX_PATH) return {};
    return length ? std::wstring(path, length) : localstats::SandboxFolder();
}

std::string ReadMissionReceipt(const std::wstring& folder, const wchar_t* name)
{
    if (folder.empty()) return {};
    const auto path = folder + name;
    HANDLE file = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
        nullptr, OPEN_EXISTING, FILE_FLAG_OPEN_REPARSE_POINT, nullptr);
    if (file == INVALID_HANDLE_VALUE) return {};
    FILE_ATTRIBUTE_TAG_INFO tag{};
    char bytes[113];
    DWORD length = 0;
    const bool ok = GetFileInformationByHandleEx(file, FileAttributeTagInfo, &tag, sizeof tag) &&
        !(tag.FileAttributes & FILE_ATTRIBUTE_REPARSE_POINT) && ::ReadFile(file, bytes, sizeof bytes, &length, nullptr) &&
        length < sizeof bytes;
    CloseHandle(file);
    return ok ? std::string(bytes, length) : std::string{};
}

static void* g_statusOriginal;
static operationstatus::SetCount g_statusCount;

// Only the debrief presenter calls this initializer. Let it build the real cards first.
static void ShowOperationStatus(void* panel, void* summary, void* level)
{
    using Initialize = void (*)(void*, void*, void*);
    reinterpret_cast<Initialize>(g_statusOriginal)(panel, summary, level);
    const auto receipt = ReadMissionReceipt(MissionReceiptDirectory(), L"\\operation-status.v1");
    if (receipt.empty()) return;
    const unsigned shown = operationstatus::Apply(uintptr_t(panel), receipt, g_host.api->read, g_statusCount);
    g_host.api->log(g_host.mod, "editor: operation status medal rows updated: %u", shown);
}

void InstallOperationStatus(uintptr_t game, size_t size)
{
    const auto* api = g_host.api;
    if (g_statusOriginal || !game || size < 0x1987611 || MissionReceiptDirectory().empty() ||
        api->version < 13 || api->size < offsetof(HfApi, code_matches) + sizeof api->code_matches ||
        !api->code_matches || !api->hook) return;
    if (!operationstatus::Matches(game, api->code_matches))
    {
        api->log(g_host.mod, "editor: unrecognized operation status layout, keeping game medal labels");
        return;
    }
    g_statusCount = reinterpret_cast<operationstatus::SetCount>(game + operationstatus::CountSetter);
    if (api->hook(g_host.mod, game + operationstatus::InitializePanel, reinterpret_cast<void*>(ShowOperationStatus), &g_statusOriginal))
        api->log(g_host.mod, "editor: operation status display hook unavailable");
}
}
