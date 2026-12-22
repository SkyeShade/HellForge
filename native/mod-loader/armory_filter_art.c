/* SPDX-License-Identifier: GPL-3.0-only */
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

static void AfLocalSkull(AfButton *button)
{
    static unsigned char pixels[AF_SKULL_BYTES];
    const wchar_t ticket[] = L"armory-skull.ref", cache[] = L"..\\session\\armory-art\\";
    wchar_t path[MAX_PATH], tag[AF_SKULL_TAG + 1];
    DWORD n = GetEnvironmentVariableW(L"HELLFORGE_MODLOADER_PLAN", path, MAX_PATH);
    if (!n || n >= MAX_PATH) return;
    wchar_t *slash = wcsrchr(path, L'\\');
    if (!slash) return;
    slash[1] = 0;
    if (wcslen(path) + sizeof ticket / sizeof *ticket > MAX_PATH) return;
    wcscat(path, ticket);
    FILE *file = _wfopen(path, L"rb");
    if (!file) return;
    bool valid = AfReadSkullTag(file, tag);
    fclose(file);
    if (!valid) return;
    LoaderFolder(path, MAX_PATH);
    if (!path[0] || wcslen(path) + sizeof cache / sizeof *cache + AF_SKULL_TAG + 5 > MAX_PATH) return;
    wcscat(path, cache);
    wcscat(path, tag);
    wcscat(path, L".rgba");
    file = _wfopen(path, L"rb");
    if (!file) return;
    AfReadSkull(file, pixels, &button->local_skull);
    fclose(file);
}
