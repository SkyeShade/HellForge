#ifndef VPM_MBM_OVERFLOW_REGISTRY_H
#define VPM_MBM_OVERFLOW_REGISTRY_H
#include <stdint.h>
#include <stddef.h>
enum { MBM_OVERFLOW_LIMIT = 352, MBM_OVERFLOW_ID = 128, MBM_OVERFLOW_LABEL = 512, MBM_OVERFLOW_CATEGORY = 260 };
typedef struct MbmOverflowRow {
    char id[MBM_OVERFLOW_ID], label[MBM_OVERFLOW_LABEL], category[MBM_OVERFLOW_CATEGORY];
    uint32_t key; int configured;
} MbmOverflowRow;
typedef struct MbmOverflowRegistry { MbmOverflowRow rows[MBM_OVERFLOW_LIMIT]; size_t count; } MbmOverflowRegistry;
enum MbmOverflowResult { MBM_OVERFLOW_FULL = -2, MBM_OVERFLOW_CONFLICT = -1, MBM_OVERFLOW_INVALID = 0,
    MBM_OVERFLOW_EXISTING = 1, MBM_OVERFLOW_ADDED = 2 };
const MbmOverflowRow *mbm_overflow_lookup(const MbmOverflowRegistry *r, const char *id);
int mbm_overflow_add(MbmOverflowRegistry *r, const char *id, const char *label, const char *category, uint32_t key);
int mbm_overflow_rebind(MbmOverflowRegistry *r, const char *id, uint32_t key);
int mbm_overflow_can_bind(uint32_t key);
int mbm_overflow_parse_key(const char *value, uint32_t *key);
int mbm_overflow_format_key(uint32_t key, char *text, size_t size);
int mbm_overflow_sample(const MbmOverflowRegistry *r, const char *id, int focused, int menu_open,
    int (*read_key)(uint32_t key, void *user), void *user);
#endif
