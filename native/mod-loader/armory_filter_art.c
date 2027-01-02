/* SPDX-License-Identifier: GPL-3.0-only */
#include <wchar.h>
enum { AF_SKULL_SIDE = 64, AF_SKULL_BYTES = AF_SKULL_SIDE * AF_SKULL_SIDE * 4, AF_SKULL_TAG = 64 };

static bool AfReadSkullTag(FILE *file, wchar_t *tag)
{
    for (unsigned i = 0; i < AF_SKULL_TAG; ++i) {
        int c = fgetc(file);
        if (!(c >= '0' && c <= '9') && !(c >= 'A' && c <= 'F')) return false;
        tag[i] = (wchar_t)c;
    }
    tag[AF_SKULL_TAG] = 0;
    return fgetc(file) == EOF && !ferror(file);
}

static bool AfReadSkull(FILE *file, unsigned char *pixels, AfSkull *out)
{
    *out = (AfSkull){0};
    if (fread(pixels, 1, AF_SKULL_BYTES, file) != AF_SKULL_BYTES || fgetc(file) != EOF || ferror(file)) return false;
    for (unsigned i = 3; i < AF_SKULL_BYTES; i += 4)
        if (pixels[i]) {
            *out = (AfSkull){pixels, AF_SKULL_SIDE, AF_SKULL_SIDE, AF_SKULL_BYTES};
            return true;
        }
    return false;
}

/* The session tickets and cache are regular local files. Resolve the loader's sibling before
 * applying Windows' extended path spelling, which does not fold ".." components. */
static bool AfArtLeaf(wchar_t *path, size_t capacity, const wchar_t *leaf)
{
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash || (size_t)(slash + 1 - path) + wcslen(leaf) >= capacity) return false;
    wcscpy(slash + 1, leaf);
    return true;
}

static bool AfArtLongPath(wchar_t *path, size_t capacity)
{
    size_t n = wcslen(path);
    if (n < MAX_PATH || !wcsncmp(path, L"\\\\?\\", 4)) return true;
    bool unc = !wcsncmp(path, L"\\\\", 2);
    if (!unc && !(n >= 3 && path[1] == L':' && path[2] == L'\\')) return false;
    const wchar_t *prefix = unc ? L"\\\\?\\UNC\\" : L"\\\\?\\";
    size_t skip = unc ? 2 : 0, add = wcslen(prefix);
    if (add + n - skip >= capacity) return false;
    wmemmove(path + add, path + skip, n - skip + 1);
    wmemcpy(path, prefix, add);
    return true;
}

static void AfReadLocalSkull(AfButton *button, wchar_t *path, DWORD capacity)
{
    static unsigned char pixels[AF_SKULL_BYTES];
    wchar_t tag[AF_SKULL_TAG + 1], asset[sizeof L"session\\armory-art\\.rgba" / sizeof(wchar_t) + AF_SKULL_TAG] = L"session\\armory-art\\";
    DWORD n = GetEnvironmentVariableW(L"HELLFORGE_MODLOADER_PLAN", path, capacity);
    if (!n || n >= capacity || !AfArtLeaf(path, capacity, L"armory-skull.ref") || !AfArtLongPath(path, capacity)) return;
    FILE *file = _wfopen(path, L"rb");
    if (!file) return;
    bool valid = AfReadSkullTag(file, tag);
    fclose(file);
    if (!valid) return;
    wcscat(asset, tag);
    wcscat(asset, L".rgba");
    LoaderFolder(path, capacity);
    size_t length = wcslen(path);
    if (!length || path[length - 1] != L'\\') return;
    path[length - 1] = 0;
    if (!AfArtLeaf(path, capacity, asset) || !AfArtLongPath(path, capacity)) return;
    file = _wfopen(path, L"rb");
    if (!file) return;
    AfReadSkull(file, pixels, &button->local_skull);
    fclose(file);
}

static void AfLocalSkull(AfButton *button)
{
    enum { PATH_CAPACITY = 32768 };
    wchar_t *path = malloc(PATH_CAPACITY * sizeof *path);
    if (!path) return;
    AfReadLocalSkull(button, path, PATH_CAPACITY);
    free(path);
}
