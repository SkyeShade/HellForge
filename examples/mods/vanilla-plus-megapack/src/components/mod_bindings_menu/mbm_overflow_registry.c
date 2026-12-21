#include "mbm_overflow_registry.h"
#include <string.h>
#include <stdio.h>

static int valid_text(const char *text, size_t size)
{
    return text && *text && strlen(text) < size;
}
static MbmOverflowRow *lookup_mut(MbmOverflowRegistry *r, const char *id)
{
    if (id) for (size_t i = 0; i < r->count; ++i)
        if (!strcmp(r->rows[i].id, id)) return &r->rows[i];
    return NULL;
}
const MbmOverflowRow *mbm_overflow_lookup(const MbmOverflowRegistry *r, const char *id)
{
    if (id) for (size_t i = 0; i < r->count; ++i)
        if (!strcmp(r->rows[i].id, id)) return &r->rows[i];
    return NULL;
}
int mbm_overflow_can_bind(uint32_t key)
{
    return key == 8 || key == 9 || key == 13 || key == 32 ||
        (key >= 33 && key <= 46) || (key >= '0' && key <= '9') ||
        (key >= 'A' && key <= 'Z') || (key >= 96 && key <= 111) ||
        (key >= 112 && key <= 135 && key != 115) ||
        (key >= 186 && key <= 192) || (key >= 219 && key <= 222) || key == 226;
}
int mbm_overflow_add(MbmOverflowRegistry *r, const char *id, const char *label, const char *category, uint32_t key)
{
    if (!valid_text(id, MBM_OVERFLOW_ID) || !valid_text(label, MBM_OVERFLOW_LABEL) ||
        !valid_text(category, MBM_OVERFLOW_CATEGORY) || (key && !mbm_overflow_can_bind(key)))
        return MBM_OVERFLOW_INVALID;
    MbmOverflowRow *row = lookup_mut(r,id);
    if (row)
        return !strcmp(row->label,label) && !strcmp(row->category,category)
            ? MBM_OVERFLOW_EXISTING : MBM_OVERFLOW_CONFLICT;
    if (r->count >= MBM_OVERFLOW_LIMIT) return MBM_OVERFLOW_FULL;
    row = &r->rows[r->count++];
    strcpy(row->id,id);
    strcpy(row->label,label);
    strcpy(row->category,category);
    row->key=key; row->configured=key != 0;
    return MBM_OVERFLOW_ADDED;
}
int mbm_overflow_rebind(MbmOverflowRegistry *r, const char *id, uint32_t key)
{
    MbmOverflowRow *row = lookup_mut(r,id);
    if (!row || (key && !mbm_overflow_can_bind(key))) return 0;
    row->key=key; row->configured=1;
    return 1;
}
int mbm_overflow_parse_key(const char *value, uint32_t *key)
{
    if (!value || !key) return 0;
    if (!strcmp(value,"cleared")) { *key=0; return 1; }
    if (strncmp(value,"vk:",3)) return 0;
    value += 3;
    if (*value < '1' || *value > '9') return 0;
    uint32_t k=0;
    do {
        if (*value < '0' || *value > '9') return 0;
        k=10*k+(uint32_t)(*value-'0');
        if (k > 255) return 0;
    } while (*++value);
    if (!mbm_overflow_can_bind(k)) return 0;
    *key=k;
    return 1;
}
int mbm_overflow_format_key(uint32_t key, char *text, size_t size)
{
    if (!text || size < 8 || (key && !mbm_overflow_can_bind(key))) return 0;
    if (!key) strcpy(text,"cleared");
    else (void)snprintf(text,size,"vk:%u",(unsigned)key);
    return 1;
}
int mbm_overflow_sample(const MbmOverflowRegistry *r, const char *id, int focused, int menu_open,
    int (*read_key)(uint32_t key, void *user), void *user)
{
    const MbmOverflowRow *row=mbm_overflow_lookup(r,id);
    if (!row) return -1;
    return row->key && focused && !menu_open && read_key && read_key(row->key,user);
}
