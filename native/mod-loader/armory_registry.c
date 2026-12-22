/* SPDX-License-Identifier: GPL-3.0-only */
typedef struct ArmoryRegistration
{
    uint64_t entity;
    uint32_t id, group;
} ArmoryRegistration;

static SRWLOCK g_armoryRegistryLock = SRWLOCK_INIT;
static ArmoryRegistration g_armoryRegistry[REG_MAP_SLOTS];
static int g_armoryRegistryCount, g_armoryRegistryHasModded;

static int ArmoryWeaponryType(uint32_t type)
{
    return type == 1 || type == 3 || type == 4;
}

/* Publish only after admission or a live commit. The Armory never reads staged registrations. */
static void ArmoryRegistryPublish(int committed)
{
    AcquireSRWLockExclusive(&g_armoryRegistryLock);
    committed = committed && g_armoryRegistryCount >= 0;
    g_armoryRegistryCount = committed ? 0 : -1;
    int hasModded = 0;
    for (int i = 0; committed && i < g_weaponCount; ++i)
    {
        const Weapon* w = &g_weapons[i];
        if (w->plain || w->state != 1 || w->tomb) continue;
        if (g_armoryRegistryCount == (int)REG_MAP_SLOTS) { g_armoryRegistryCount = -1; break; }
        const uint32_t group = !w->mod ? 0 : w->armoryBackport ? HF_CONTENT_ARMORY_BACKPORT : HF_CONTENT_ARMORY_MODDED;
        g_armoryRegistry[g_armoryRegistryCount++] = (ArmoryRegistration){w->entity, w->id, group};
        hasModded |= group == HF_CONTENT_ARMORY_MODDED && ArmoryWeaponryType(w->armoryType);
    }
    g_armoryRegistryHasModded = g_armoryRegistryCount >= 0 && hasModded;
    ReleaseSRWLockExclusive(&g_armoryRegistryLock);
}

static int ArmoryRegistryHasModded(void)
{
    AcquireSRWLockShared(&g_armoryRegistryLock);
    int hasModded = g_armoryRegistryHasModded;
    ReleaseSRWLockShared(&g_armoryRegistryLock);
    return hasModded;
}
