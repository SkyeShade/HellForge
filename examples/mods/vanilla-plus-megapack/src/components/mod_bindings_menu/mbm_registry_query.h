#ifndef VPM_MBM_REGISTRY_QUERY_H
#define VPM_MBM_REGISTRY_QUERY_H
#include <stdint.h>
#include "../../core/vpm.h"

/* Read-only, in-tree access to an existing Mod Bindings Menu record.
 * Call on the game thread after component startup, without concurrent
 * lifecycle or registry work. id is an exact, NUL-terminated registered
 * "component.binding" identifier. No alternate hash or label lookup.
 * Returns 1 on a match; 0 for invalid ID, unavailable backend or no match.
 * Slot zero means automatic/extended, not a fixed native assignment.
 * This is not the external vpm_mbm_api registration ABI.
 */
typedef struct VpmMbmRegistryInfo {
    uint32_t revision;
    uint32_t fixed_slot;
    int extended;
} VpmMbmRegistryInfo;

int vpm_mbm_registry_query(const char *id, VpmMbmRegistryInfo *out);
/* Registration needs an explicit, real pack component owner. Serialize
 * with native MBM registration on the game thread. Raw IDs are copied and
 * retained for the session; no caller function or string pointers survive.
 * The owner's new generation must re-register before the row queries active.
 * Native slot 0 is automatic, 1..7 fixed; no extended fallback.
 * No DLL registration export or caller inference is promised here. */
int vpm_mbm_register_owned_native(VpmComponent *owner, const char *id,
    const char *label, const char *category, uint32_t slot, const char **error);
#endif
