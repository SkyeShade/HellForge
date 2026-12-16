/* Native binding API v1, using the 64-bit table layout.
 * Calls must be on the same serialized game-thread context as MBM.
 * Either a text label or existing localization ID; category defaults to MODS. No caller-address inference.
 * The capacity field reflects the stock 36-action allocator, not 388.
 * Registration data is copied; accepted rows belong to the pack session.
 * The table is valid only while this pack DLL remains loaded. */
#ifndef VPM_MBM_H
#define VPM_MBM_H
#include <stdint.h>
typedef struct {
    const char *label;                /* NULL is permitted with a nonzero label_id */
    uint32_t label_id;
    uint32_t padding;
    const char *category;             /* NULL: MODS */
    uint32_t slot;                    /* 0 = automatic; fixed requests are 1..7 */
    uint32_t backend;                 /* 0 = native then keyboard overflow, 1 = native only, 2 = keyboard overflow only */
} vpm_mbm_spec;
typedef struct {
    uint32_t backend;                 /* 0=native action, 1=software keyboard overflow */
    uint32_t slot;                    /* 0 for automatically assigned native actions */
    uint32_t reserved[2];
} vpm_mbm_info;
typedef struct {
    uint32_t version, size, capacity;
    uint32_t padding;
    int32_t (*register_binding)(const char *id, const vpm_mbm_spec *, const char **error);
    int32_t (*is_down)(const char *id); /* -1 unknown; otherwise 0/1 */
    int32_t (*binding_info)(const char *id, vpm_mbm_info *out);
    uint32_t (*revision)(void);
    int32_t (*ready)(void);
} vpm_mbm_table;
#ifdef _WIN32
#define MBM_EXPORT __declspec(dllexport)
#else
#define MBM_EXPORT
#endif
MBM_EXPORT const vpm_mbm_table *vpm_mbm_api(uint32_t version);
MBM_EXPORT uint32_t vpm_mbm_total_capacity(void); /* 36 native; up to 352 software keyboard rows */
#endif
