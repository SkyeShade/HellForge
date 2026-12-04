/* Two copied projectiles with one damage donor. All UI actions use the public field API. */
static uint32_t g_copyFixtureDonors[2][DMG_ROW / 4];
static uint32_t g_copyFixtureSource;
static uintptr_t CopyFixtureTable(const char* component, uint64_t id, int* ready)
{
    if (!strcmp(component, "DamageInfo")) { *ready = 1; return id == 4 ? (uintptr_t)g_copyFixtureDonors[0] : id == g_copyFixtureSource ? (uintptr_t)g_copyFixtureDonors[1] : 0; }
    return EditorTableRowOf(component, id, ready);
}

static void CopyFixtureSet(HfMod* mod, uint32_t id, const HfField* field, double value)
{
    HfValue v = {field->type, value, 0};
    assert(ApiSetLive(mod, id, field, &v, 0) == HF_APPLIES_NOW);
}

static double CopyFixtureRead(HfMod* mod, uint32_t id, const HfField* f)
{
    HfLiveValue v;
    assert(ApiGetLive(mod, id, f, &v) == HF_APPLIES_NOW);
    return v.now.number;
}

static void CopyFixtureAllFields(HfMod* editor, uint32_t target)
{
    for (int i = 0; i < kCopyDamage.count; ++i)
    {
        const SdkField* definition = &kCopyDamage.fields[i];
        for (uint16_t lane = 0; lane < definition->size; lane += 4)
        {
            HfField field = {"ProjectileDamage", kCopyDamage.layout, (uint16_t)(definition->offset + lane), 4, definition->type, 0};
            double expected = definition->ref == REF_STATUS ? 0 : definition->type == HF_TYPE_F32 ? 3.25 : 73;
            CopyFixtureSet(editor, target, &field, expected);
            assert(CopyFixtureRead(editor, target, &field) == expected);
            assert(ApiSetLive(editor, target, &field, NULL, 0) && !g_projectiles[target - PRJ_VANILLA].damageEdit.mask);
        }
    }
}

static void CopyFixtureStatuses(HfMod* editor, uint32_t target, uint32_t sibling)
{
    HfField kinds[4], strengths[4];
    CopyDamage* copy = &g_projectiles[target - PRJ_VANILLA].damageEdit;
    for (uint16_t slot = 0; slot < 4; ++slot)
    {
        kinds[slot] = (HfField){"ProjectileDamage", kCopyDamage.layout, (uint16_t)(44 + 8 * slot), 4, HF_TYPE_U32, 0};
        strengths[slot] = (HfField){"ProjectileDamage", kCopyDamage.layout, (uint16_t)(48 + 8 * slot), 4, HF_TYPE_F32, 0};
    }
    /* Stock fields accept a gap, so do not silently clear the later slot. */
    CopyFixtureSet(editor, target, &kinds[3], kRefStatuses[3]);
    assert(RefStatusGap((uintptr_t)copy->row, kinds[3].offset, kRefStatuses[3]));
    for (unsigned slot = 0; slot < 4; ++slot)
    {
        CopyFixtureSet(editor, target, &kinds[slot], kRefStatuses[slot]);
        CopyFixtureSet(editor, target, &strengths[slot], 1.25 + slot);
    }
    assert(!RefStatusGap((uintptr_t)copy->row, kinds[3].offset, kRefStatuses[3]));
    for (unsigned slot = 0; slot < 4; ++slot)
    {
        assert(CopyFixtureRead(editor, target, &kinds[slot]) == kRefStatuses[slot]);
        assert(CopyFixtureRead(editor, target, &strengths[slot]) == 1.25 + slot);
        assert(CopyFixtureRead(editor, sibling, &kinds[slot]) == 0 && CopyFixtureRead(editor, sibling, &strengths[slot]) == 0);
    }
    for (int slot = 3; slot >= 0; --slot)
    {
        assert(ApiSetLive(editor, target, &strengths[slot], NULL, HF_LIVE_BASE));
        assert(ApiSetLive(editor, target, &kinds[slot], NULL, HF_LIVE_BASE));
        assert(CopyFixtureRead(editor, target, &kinds[slot]) == 0 && CopyFixtureRead(editor, target, &strengths[slot]) == 0);
    }
    assert(!copy->mask);
}

static void CopiedProjectileFieldsSession(uint32_t start, uint32_t custom)
{
    g_copyFixtureSource = custom;
    uint8_t projectileRows[2][PRJ_ROW] = {{0}};
    uint32_t source = 4;
    HfMod editor = {0};
    strcpy(editor.id, EDITOR_ID);
    editor.log = INVALID_HANDLE_VALUE;
    for (uint32_t k = 0; k < 2; ++k)
    {
        memset(&g_projectiles[start + k], 0, sizeof g_projectiles[start + k]);
        g_projectiles[start + k].row = projectileRows[k];
        g_projectiles[start + k].type = PRJ_VANILLA + start + k;
        g_projectiles[start + k].damageDefault = g_projectiles[start + k].damageSource = source;
        memcpy(projectileRows[k] + PRJ_DAMAGE_AT, &source, 4);
        for (uint32_t j = 0; j < DMG_ROW / 4; ++j) g_copyFixtureDonors[k][j] = k * 100 + j;
        g_copyFixtureDonors[k][0] = k ? custom : source;
        memset(g_copyFixtureDonors[k] + 11, 0, 8 * sizeof(uint32_t));
    }
    uint32_t before[2][DMG_ROW / 4];
    memcpy(before, g_copyFixtureDonors, sizeof before);
    g_projectileCount = g_projectilesIn = start + 2; g_projectileState = 1;
    g_damageTable = calloc(DMG_POINTERS, 8);
    assert(g_damageTable);
    g_tableRow = CopyFixtureTable;
    HfField standard = {"ProjectileDamage", 25480438u, 4, 4, HF_TYPE_I32, 0};
    HfField durable = {"ProjectileDamage", 25480438u, 8, 4, HF_TYPE_I32, 0};
    HfField link = {"CopiedProjectileLink", 25480438u, PRJ_DAMAGE_AT, 4, HF_TYPE_U32, 0};
    uint32_t target = PRJ_VANILLA + start, sibling = target + 1;
    CopyFixtureAllFields(&editor, target);
    CopyFixtureStatuses(&editor, target, sibling);
    assert(!memcmp(projectileRows[0] + PRJ_DAMAGE_AT, &source, 4));
    assert(CopyFixtureRead(&editor, target, &standard) == 1);
    assert(!g_projectiles[target - PRJ_VANILLA].damageEdit.mask);
    CopyFixtureSet(&editor, target, &standard, 88); CopyFixtureSet(&editor, target, &durable, 77);
    uint32_t own = PrivateDamageId(&g_projectiles[target - PRJ_VANILLA]);
    assert(*(uintptr_t*)(g_damageTable + (size_t)own * 8) == (uintptr_t)g_projectiles[target - PRJ_VANILLA].damageEdit.row);
    assert(!memcmp(projectileRows[0] + PRJ_DAMAGE_AT, &own, 4));
    assert(CopyFixtureRead(&editor, target, &link) == 4);
    assert(CopyFixtureRead(&editor, sibling, &standard) == 1);
    CopyFixtureSet(&editor, target, &link, custom);
    assert(CopyFixtureRead(&editor, target, &link) == custom && CopyFixtureRead(&editor, target, &standard) == 88);
    HfLiveValue value;
    assert(ApiGetLive(&editor, target, &standard, &value) && value.base.number == 101);
    assert(ApiSetLive(&editor, target, &standard, NULL, HF_LIVE_BASE));
    assert(g_projectiles[target - PRJ_VANILLA].damageEdit.row[1] == 101 && g_projectiles[target - PRJ_VANILLA].damageEdit.row[2] == 77);
    assert(ApiSetLive(&editor, target, &durable, NULL, 0));
    assert(CopyFixtureRead(&editor, target, &durable) == 102);
    assert(!memcmp(projectileRows[0] + PRJ_DAMAGE_AT, &custom, 4));
    assert(ApiSetLive(&editor, target, &link, NULL, HF_LIVE_BASE));
    assert(!memcmp(projectileRows[0] + PRJ_DAMAGE_AT, &source, 4));
    assert(CopyFixtureRead(&editor, sibling, &link) == 4 && !memcmp(before, g_copyFixtureDonors, sizeof before));
    free(g_damageTable); g_damageTable = NULL; g_tableRow = EditorTableRowOf;
    g_projectileCount = g_projectilesIn = 0; g_projectileState = 0;
    memset(g_projectiles + start, 0, 2 * sizeof *g_projectiles);
}

static void CopiedProjectileFieldsFixture(void)
{
    CopiedProjectileFieldsSession(0, DMG_VANILLA);
    CopiedProjectileFieldsSession(3, DMG_VANILLA + 15);
}
