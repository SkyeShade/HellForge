/* The item's snapshots, separate from the whole-editor presets and Local Stats. */
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <set>
#include <string>
#include <tuple>
#include <vector>
#include "json.h"
#include "custom_status_settings.h"
#include "custom_status_choices.h"
#include "local_stats.h"

namespace editorapp::itempresets
{
struct Field { std::string category, target, key; double value; std::string reference{}; };
struct Preset { std::string id, name; std::vector<Field> fields; customstatus::Overrides statuses; };

inline constexpr const char* FORMAT = "hellforge-item-preset";
inline constexpr size_t MAX_FIELDS = 4096;
inline constexpr const char* STATUS_ROWS = "custom_status_overrides";

inline std::string TrimName(const std::string& name)
{
    size_t start = name.find_first_not_of(" \t\r\n");
    return start == std::string::npos ? "" : name.substr(start, name.find_last_not_of(" \t\r\n") - start + 1);
}

inline bool GoodName(const std::string& name)
{
    return !name.empty() && name.size() <= 96 &&
        std::none_of(name.begin(), name.end(), [](unsigned char c) { return c < 32 || c == 127; }) &&
        MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, name.data(), (int)name.size(), nullptr, 0) > 0;
}

inline bool SameName(const std::string& a, const std::string& b)
{
    std::wstring wa = hfjson::Wide(a), wb = hfjson::Wide(b);
    return CompareStringOrdinal(wa.c_str(), -1, wb.c_str(), -1, TRUE) == CSTR_EQUAL;
}

/* Older readers keep seeing the unchanged p-/d- names and 32-digit IDs. */
inline bool TypedId(const std::string& id) { return id.rfind("q-", 0) == 0; }

inline bool IdOk(const std::string& id)
{
    const size_t prefix = TypedId(id) ? 2 : 0;
    return id.size() == 32 + prefix && id.find_first_not_of("0123456789abcdef", prefix) == std::string::npos;
}

inline std::wstring ItemSegment(const std::string& item)
{
    if (item.empty() || item.size() > 120) return {};
    const wchar_t* hex = L"0123456789abcdef";
    std::wstring path = L"i-";
    for (unsigned char c : item) { path += hex[c >> 4]; path += hex[c & 15]; }
    return path;
}

inline bool Ordinary(DWORD attrs, bool dir)
{
    return attrs != INVALID_FILE_ATTRIBUTES && !(attrs & FILE_ATTRIBUTE_REPARSE_POINT) &&
        ((attrs & FILE_ATTRIBUTE_DIRECTORY) != 0) == dir;
}

inline bool Directory(const std::wstring& path, bool make)
{
    if (make && !CreateDirectoryW(path.c_str(), nullptr) && GetLastError() != ERROR_ALREADY_EXISTS) return false;
    return Ordinary(GetFileAttributesW(path.c_str()), true);
}

inline std::wstring LongPath(const std::wstring& path)
{
    if (path.empty() || path.rfind(L"\\\\?\\", 0) == 0) return path;
    std::wstring full(32768, L'\0');
    DWORD n = GetFullPathNameW(path.c_str(), (DWORD)full.size(), full.data(), nullptr);
    if (!n || n >= full.size()) return {};
    full.resize(n);
    return full.rfind(L"\\\\", 0) == 0 ? L"\\\\?\\UNC\\" + full.substr(2) : L"\\\\?\\" + full;
}

inline std::string NewId()
{
    static std::atomic<unsigned> sequence{0};
    FILETIME now;
    GetSystemTimeAsFileTime(&now);
    char id[33];
    snprintf(id, sizeof id, "%08x%08x%08x%08x", (unsigned)now.dwHighDateTime, (unsigned)now.dwLowDateTime,
        (unsigned)GetCurrentProcessId(), sequence.fetch_add(1));
    return id;
}

inline hfjson::Value Document(const std::string& item, const std::string& name, const std::vector<Field>& fields)
{
    using hfjson::Value;
    Value doc, rows;
    doc.kind = Value::Object;
    rows.kind = Value::Array;
    for (const auto& f : fields)
    {
        Value row;
        row.kind = Value::Object;
        row.members.emplace_back("category", Value::MakeString(f.category));
        row.members.emplace_back("target", Value::MakeString(f.target));
        row.members.emplace_back("key", Value::MakeString(f.key));
        char number[32];
        snprintf(number, sizeof number, "%.17g", f.value);
        Value value;
        value.kind = Value::Number;
        value.text = number;
        row.members.emplace_back("value", f.reference.empty() ? std::move(value) : Value::MakeString(f.reference));
        rows.items.push_back(std::move(row));
    }
    doc.members.emplace_back("format", Value::MakeString(FORMAT));
    doc.members.emplace_back("version", Value::MakeNumber(1, true));
    doc.members.emplace_back("item", Value::MakeString(item));
    doc.members.emplace_back("name", Value::MakeString(name));
    doc.members.emplace_back("fields", std::move(rows));
    return doc;
}

inline bool AddTypedFields(hfjson::Value& doc, const customstatus::Overrides& statuses)
{
    hfjson::Value section;
    section.kind = hfjson::Value::Object;
    if (!customstatus::WriteOverrides(section, statuses)) return false;
    doc.At("version") = hfjson::Value::MakeNumber(2, true);
    doc.At(STATUS_ROWS) = std::move(section.At(STATUS_ROWS));
    return true;
}

inline const char* FieldProblem(const std::vector<Field>& fields, size_t statuses = 0)
{
    if (fields.empty() && !statuses) return "No applied values to save for this item";
    if (statuses > MAX_FIELDS || fields.size() > MAX_FIELDS - statuses) return "The item preset has more than 4096 fields";
    std::set<std::tuple<std::string, std::string, std::string>> seen;
    for (const auto& f : fields)
    {
        if (f.category.empty() || f.target.empty() || f.key.empty()) return "An item preset field is missing its identity";
        if (!(f.reference.empty() ? std::isfinite(f.value) : localstats::ExplosionReferenceKey(f.key) &&
            customstatus::QualifiedSeparator(f.reference) != std::string::npos))
            return "An item preset field is not a finite number or a qualified reference";
        if (!seen.emplace(f.category, f.target, f.key).second) return "The item preset contains the same field twice";
    }
    return nullptr;
}
inline bool ReadTypedFields(const hfjson::Value& doc, bool typed, customstatus::Overrides& out)
{
    const auto* rows = doc.Find(STATUS_ROWS, hfjson::Value::Array);
    if (!typed) return !doc.Find(STATUS_ROWS);
    if (!rows || rows->items.empty() || rows->items.size() > MAX_FIELDS) return false;
    out = customstatus::ReadOverrides(doc);
    return out.size() == rows->items.size();
}

inline bool Decode(const std::string& item, const std::string& text, Preset* out, bool typed = false)
{
    using hfjson::Value;
    Value doc;
    if (!hfjson::Parse(text, &doc, nullptr) || doc.kind != Value::Object || doc.GetString("format") != FORMAT ||
        doc.GetNumber("version", 0) != (typed ? 2 : 1) || doc.GetString("item") != item) return false;
    const Value* rows = doc.Find("fields", Value::Array);
    std::string name = doc.GetString("name");
    if (!rows || rows->items.size() > MAX_FIELDS || !GoodName(name) || TrimName(name) != name) return false;
    std::vector<Field> fields;
    for (const auto& row : rows->items)
    {
        const Value* value = row.Find("value");
        if (!value || (value->kind != Value::Number && value->kind != Value::String) ||
            (value->kind == Value::String && customstatus::QualifiedSeparator(value->text) == std::string::npos)) return false;
        fields.push_back({row.GetString("category"), row.GetString("target"), row.GetString("key"), value->AsNumber(),
            value->kind == Value::String ? value->text : std::string{}});
    }
    customstatus::Overrides statuses;
    if (!ReadTypedFields(doc, typed, statuses) || FieldProblem(fields, statuses.size())) return false;
    out->name = std::move(name);
    out->fields = std::move(fields);
    out->statuses = std::move(statuses);
    return true;
}

/* Writers take the lock before reading names or deleting a file by id. Readers see only completed files. */
struct StoreLock
{
    HANDLE handle;
    explicit StoreLock(const std::wstring& path) : handle(CreateFileW(path.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr,
        OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL | FILE_FLAG_OPEN_REPARSE_POINT, nullptr)) {}
    ~StoreLock() { if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle); }
    StoreLock(const StoreLock&) = delete;
    StoreLock& operator=(const StoreLock&) = delete;
    bool Ok() const
    {
        BY_HANDLE_FILE_INFORMATION info;
        return handle != INVALID_HANDLE_VALUE && GetFileInformationByHandle(handle, &info) && Ordinary(info.dwFileAttributes, false);
    }
};

inline bool WriteNew(const std::wstring& path, const std::string& text)
{
    if (text.size() >= (size_t)hfjson::MAX_FILE_BYTES) return false;
    std::wstring temporary = path + L".tmp";
    HANDLE file = CreateFileW(temporary.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (file == INVALID_HANDLE_VALUE) return false;
    DWORD written = 0;
    bool ok = WriteFile(file, text.data(), (DWORD)text.size(), &written, nullptr) && written == text.size();
    CloseHandle(file);
    ok = ok && MoveFileExW(temporary.c_str(), path.c_str(), MOVEFILE_WRITE_THROUGH);
    if (!ok) DeleteFileW(temporary.c_str());
    return ok;
}

class Store
{
    std::wstring root, segment;
    std::string item;
    bool sandboxed;

    std::wstring Items() const { return root + L"\\items"; }
    std::wstring Folder() const { return Items() + L"\\" + segment; }
    std::wstring Path(const std::string& id, bool deleted = false) const
    {
        const bool typed = TypedId(id);
        const std::wstring prefix = typed ? (deleted ? L"\\r-" : L"\\q-") : (deleted ? L"\\d-" : L"\\p-");
        return Folder() + prefix + std::wstring(id.begin() + (typed ? 2 : 0), id.end()) + L".json";
    }
    std::wstring LockPath() const { return Folder() + L"\\write.lock"; }
    bool FolderOk(bool make) const
    {
        return !root.empty() && !segment.empty() && Directory(root, make) && Directory(Items(), make) && Directory(Folder(), make);
    }
    bool ReadFile(const std::string& id, Preset* out) const
    {
        if (!IdOk(id)) return false;
        std::wstring path = Path(id);
        std::string text;
        if (!Ordinary(GetFileAttributesW(path.c_str()), false) || !hfjson::ReadFile(path, &text) || !Decode(item, text, out, TypedId(id))) return false;
        out->id = id;
        return true;
    }

    bool Scan(std::vector<Preset>* out) const
    {
        WIN32_FIND_DATAW found;
        HANDLE find = FindFirstFileW((Folder() + L"\\*.json").c_str(), &found);
        if (find == INVALID_HANDLE_VALUE) return GetLastError() == ERROR_FILE_NOT_FOUND;
        bool all = true;
        do
        {
            std::wstring file = found.cFileName;
            if (file.size() != 39 || file[1] != L'-' || (file[0] != L'p' && file[0] != L'q') ||
                file.substr(34) != L".json" || file.find_first_not_of(L"0123456789abcdef", 2) != 34) continue;
            std::string id(file.begin() + (file[0] == L'p' ? 2 : 0), file.begin() + 34);
            Preset p;
            if (ReadFile(id, &p)) out->push_back(std::move(p));
            else all = false;
        } while (FindNextFileW(find, &found));
        all = all && GetLastError() == ERROR_NO_MORE_FILES;
        FindClose(find);
        return all;
    }

public:
    Store(const std::wstring& presetsRoot, const std::string& object, bool sandboxed = false)
        : root(LongPath(presetsRoot)), segment(ItemSegment(object)), item(object), sandboxed(sandboxed) {}

    std::vector<Preset> List() const
    {
        std::vector<Preset> out;
        if (FolderOk(false)) Scan(&out);
        std::sort(out.begin(), out.end(), [](const Preset& a, const Preset& b) { return a.name < b.name || (a.name == b.name && a.id < b.id); });
        return out;
    }

    bool Read(const std::string& id, Preset* out) const { return FolderOk(false) && ReadFile(id, out); }

    bool Save(const std::string& input, const std::vector<Field>& fields, Preset* out, std::string* error) const
    {
        return Save(input, fields, {}, out, error);
    }

    bool Save(const std::string& input, const std::vector<Field>& fields, const customstatus::Overrides& statuses,
        Preset* out, std::string* error) const
    {
        auto fail = [&](const char* why) { *error = why; return false; };
        std::string name = TrimName(input);
        if (!GoodName(name)) return fail("Enter a preset name (up to 96 bytes)");
        if (const char* problem = FieldProblem(fields, statuses.size())) return fail(problem);
        auto doc = Document(item, name, fields);
        if (!statuses.empty() && !AddTypedFields(doc, statuses)) return fail("The item preset contains an invalid status choice");
        if (!FolderOk(true)) return fail("The item presets folder cannot be opened");
        StoreLock lock(LockPath());
        if (!lock.Ok()) return fail("The item presets folder is locked");
        std::vector<Preset> current;
        if (!Scan(&current)) return fail("An existing item preset could not be read");
        for (const auto& p : current) if (SameName(p.name, name)) return fail("An item preset already uses that name");
        std::string id = (statuses.empty() ? "" : "q-") + NewId();
        if (!WriteNew(Path(id), hfjson::Write(doc))) return fail("The item preset could not be saved");
        *out = {std::move(id), std::move(name), fields, statuses};
        return true;
    }

    bool Delete(const std::string& id) const
    {
        if (!IdOk(id) || !FolderOk(false)) return false;
        StoreLock lock(LockPath());
        Preset p;
        if (!lock.Ok() || !ReadFile(id, &p)) return false;
        if (!sandboxed) return DeleteFileW(Path(id).c_str());
        /* The session runner copies back an explicit delete; a missing file is not evidence of a delete. */
        return MoveFileExW(Path(id).c_str(), Path(id, true).c_str(), MOVEFILE_WRITE_THROUGH) != 0;
    }
};
} // namespace editorapp::itempresets
