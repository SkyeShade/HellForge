_Static_assert(offsetof(HfWeapon, ammunition) == 72, "SDK 23 ammunition offset");
_Static_assert(offsetof(HfWeapon, armory_presentation) == 80, "do not reuse SDK 23 padding");
_Static_assert(sizeof(HfWeapon) == 88, "x64 descriptor size");

static void ArmoryWeaponOriginFixture(void)
{
    HfWeapon def = {0};
    def.armory_presentation = HF_WEAPON_ARMORY_BACKPORTED;
    for (uint32_t size = 80; size < sizeof def; ++size)
    {
        HfWeapon* legacy = malloc(size);
        assert(legacy != NULL);
        def.size = size;
        memcpy(legacy, &def, size);
        uint32_t padding = (uint32_t)HF_WEAPON_ARMORY_BACKPORTED;
        memcpy((unsigned char*)legacy + 76, &padding, sizeof padding);
        assert(!ArmoryWeaponBackport(legacy));
        free(legacy);
    }
    def.size = sizeof def;
    assert(ArmoryWeaponBackport(&def));
    def.armory_presentation = 0;
    assert(!ArmoryWeaponBackport(&def));
    def.armory_presentation = 2;
    assert(!ArmoryWeaponBackport(&def));
}
