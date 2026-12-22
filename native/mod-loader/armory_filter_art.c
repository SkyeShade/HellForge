/* SPDX-License-Identifier: GPL-3.0-only
 * The optional local HGSART2 cache holds nine 64x64 images with a gutter above and below each.
 * Only cell seven is the skull. Never load a mod or another installation to obtain it. */
enum { ARMORY_F11_SKULL_BYTES = 64 * 64 * 4 };
enum {
    HGS_HEADER = 10,
    HGS_WIDTH = 64,
    HGS_ROWS = 66,
    HGS_CELLS = 9,
    HGS_STRIDE = HGS_WIDTH * 4,
    HGS_SKULL = 7,
    HGS_CACHE_BYTES = HGS_HEADER + HGS_CELLS * HGS_ROWS * HGS_STRIDE,
    HGS_SKULL_OFFSET = HGS_HEADER + (HGS_SKULL * HGS_ROWS + 1) * HGS_STRIDE
};
_Static_assert(HGS_CACHE_BYTES == 152074 && HGS_SKULL_OFFSET == 118538,
               "Match the verified F11 menu.6 layout");

static bool AfDecodeSkull(const void *buffer, size_t bytes, unsigned char *pixels, AfSkull *out)
{
    if (!out) return false;
    *out = (AfSkull){0};
    const unsigned char *src = buffer;
    static const unsigned char magic[] = "HGSART2";
    if (!src || !pixels || bytes != HGS_CACHE_BYTES || memcmp(src,magic,sizeof magic)) return false;
    const unsigned mask = src[8] | ((unsigned)src[9] << 8);
    if (mask >> HGS_CELLS || !(mask & (1u << HGS_SKULL))) return false;
    /* Reject damaged row layout before taking any sprite from the atlas. */
    for (unsigned n=0; n<HGS_CELLS; ++n) {
        const unsigned char *cell = src + HGS_HEADER + n*HGS_ROWS*HGS_STRIDE;
        if (memcmp(cell,cell+HGS_STRIDE,HGS_STRIDE) ||
            memcmp(cell+(HGS_ROWS-1)*HGS_STRIDE,cell+(HGS_ROWS-2)*HGS_STRIDE,HGS_STRIDE)) return false;
    }
    const unsigned char *skull = src + HGS_SKULL_OFFSET;
    bool has_alpha = false;
    for (unsigned n=3; n<ARMORY_F11_SKULL_BYTES; n+=4)
        if (skull[n]) { has_alpha=true; break; }
    if (!has_alpha) return false;
    memcpy(pixels,skull,ARMORY_F11_SKULL_BYTES);
    *out = (AfSkull){pixels,HGS_WIDTH,HGS_WIDTH,ARMORY_F11_SKULL_BYTES};
    return true;
}


static void AfLocalSkull(AfButton *button)
{
    static unsigned char pixels[ARMORY_F11_SKULL_BYTES];
    wchar_t path[MAX_PATH];
    const wchar_t suffix[] = L"ui\\header-art.rgba";
    LoaderFolder(path, MAX_PATH);
    if (!path[0] || wcslen(path) + sizeof suffix / sizeof *suffix > MAX_PATH) return;
    wcscat(path, suffix);
    FILE *file = _wfopen(path, L"rb");
    if (!file) return;
    unsigned char *buffer = malloc(HGS_CACHE_BYTES);
    if (buffer && fread(buffer,1,HGS_CACHE_BYTES,file) == HGS_CACHE_BYTES && fgetc(file) == EOF && !ferror(file))
        AfDecodeSkull(buffer,HGS_CACHE_BYTES,pixels,&button->local_skull);
    free(buffer);
    fclose(file);
}
