#ifndef HF_ARMORY_WEAPON_ORIGIN_H
#define HF_ARMORY_WEAPON_ORIGIN_H

#include <stddef.h>

/* Older x64 descriptors end at the 80-byte boundary, including their padding. */
static int ArmoryWeaponBackport(const HfWeapon* def)
{
    return def->size >= offsetof(HfWeapon, armory_presentation) + sizeof def->armory_presentation &&
        def->armory_presentation == HF_WEAPON_ARMORY_BACKPORTED;
}

#endif
