/* Two copied projectiles with one damage donor. All UI actions use the public field API. */
static uint32_t g_copyFixtureDonors[2][DMG_ROW / 4];
static uint32_t g_copyFixtureSource;
static int g_copyFixtureUnreadable;
static uintptr_t CopyFixtureTable(const char* component, uint64_t id, int* ready)
{
    if (!strcmp(component, "DamageInfo"))
    {
        *ready = 1;
        if (id == 4) return g_copyFixtureUnreadable ? 1 : (uintptr_t)g_copyFixtureDonors[0];
        return id == g_copyFixtureSource ? (uintptr_t)g_copyFixtureDonors[1] : 0;
    }
    if (!strcmp(component, "ProjectileSettings")) { *ready = g_projectileState != 0; return ApiProjectileRow((uint32_t)id); }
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
    HfValue late = {HF_TYPE_U32, kRefStatuses[3], 0};
    assert(!ApiSetLive(editor, target, &kinds[3], &late, 0) && !copy->mask);
    for (unsigned slot = 0; slot < 4; ++slot)
    {
        CopyFixtureSet(editor, target, &kinds[slot], kRefStatuses[slot]);
        CopyFixtureSet(editor, target, &strengths[slot], 1.25 + slot);
    }
    assert(!RefStatusGap((uintptr_t)copy->row, kinds[3].offset, kRefStatuses[3]));
    assert(!ApiSetLive(editor, target, &kinds[0], NULL, HF_LIVE_BASE));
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

    /* Slot two depends on an inherited first slot, including when the selected damage source changes. */
    HfField link = {"CopiedProjectileLink", kCopyLink.layout, PRJ_DAMAGE_AT, 4, HF_TYPE_U32, 0};
    HfValue other = {HF_TYPE_U32, g_copyFixtureSource, 0};
    g_copyFixtureDonors[0][11] = kRefStatuses[0];
    CopyFixtureSet(editor, target, &kinds[1], kRefStatuses[1]);
    assert(!ApiSetLive(editor, target, &link, &other, 0));
    assert(CopyFixtureRead(editor, target, &link) == 4 && CopyFixtureRead(editor, target, &kinds[1]) == kRefStatuses[1]);
    g_copyFixtureDonors[0][11] = 0;
    CopyRefreshDonor(4, (const uint8_t*)g_copyFixtureDonors[0]);
    assert(CopyFixtureRead(editor, target, &kinds[1]) == 0);
    g_copyFixtureDonors[0][11] = kRefStatuses[0];
    CopyRefreshDonor(4, (const uint8_t*)g_copyFixtureDonors[0]);
    assert(CopyFixtureRead(editor, target, &kinds[1]) == kRefStatuses[1]);
    /* Once multiple slots are hidden, clearing one must not require clearing the others first. */
    CopyFixtureSet(editor, target, &kinds[2], kRefStatuses[2]);
    g_copyFixtureDonors[0][11] = 0;
    CopyRefreshDonor(4, (const uint8_t*)g_copyFixtureDonors[0]);
    assert(CopyFixtureRead(editor, target, &kinds[1]) == 0 && CopyFixtureRead(editor, target, &kinds[2]) == 0);
    assert(ApiSetLive(editor, target, &kinds[2], NULL, HF_LIVE_BASE));
    assert(ApiSetLive(editor, target, &kinds[1], NULL, 0) && !copy->mask);
    g_copyFixtureDonors[0][11] = kRefStatuses[0];
    CopyRefreshDonor(4, (const uint8_t*)g_copyFixtureDonors[0]);
    assert(CopyFixtureRead(editor, target, &kinds[1]) == 0 && CopyFixtureRead(editor, target, &kinds[2]) == 0);
    g_copyFixtureDonors[0][11] = 0;
}

static void CopyFixtureReadIsPure(HfMod* editor, uint32_t target, const HfField* standard)
{
    CopyDamage* copy = &g_projectiles[target - PRJ_VANILLA].damageEdit;
    CopyFixtureSet(editor, target, standard, 88);
    uint32_t published[DMG_ROW / 4];
    memcpy(published, copy->row, sizeof published);
    g_copyFixtureDonors[0][2] = 31;
    assert(CopyFixtureRead(editor, target, standard) == 88);
    assert(!memcmp(published, copy->row, sizeof published));
    g_copyFixtureDonors[0][2] = 2;
    assert(ApiSetLive(editor, target, standard, NULL, 0));
}

static void CopyFixtureDonorWrites(HfMod* editor, uint32_t target, uint32_t sibling, uint32_t custom, const HfField* standard,
    const HfField* link)
{
    HfMod writer = {0};
    strcpy(writer.id, "fixture.donor");
    writer.log = INVALID_HANDLE_VALUE;
    HfField donor = {"DamageInfo", 25480438u, 8, 4, HF_TYPE_I32, 0};
    Projectile* copy = &g_projectiles[target - PRJ_VANILLA];
    Projectile* other = &g_projectiles[sibling - PRJ_VANILLA];
    CopyFixtureSet(editor, target, standard, 88);
    CopyFixtureSet(editor, sibling, link, custom);
    CopyFixtureSet(editor, sibling, standard, 66);
    CopyFixtureSet(&writer, 4, &donor, 31);
    assert(copy->damageEdit.row[1] == 88 && copy->damageEdit.row[2] == 31);
    assert(other->damageEdit.row[1] == 66 && other->damageEdit.row[2] == 102);
    assert(ApiSetLive(&writer, 4, &donor, NULL, 0));
    assert(copy->damageEdit.row[2] == 2 && other->damageEdit.row[2] == 102);
    CopyFixtureSet(&writer, 4, &donor, 33);
    EditsForget(&writer);
    assert(copy->damageEdit.row[2] == 2 && other->damageEdit.row[2] == 102);
    assert(ApiSetLive(editor, target, standard, NULL, 0));
    assert(ApiSetLive(editor, sibling, standard, NULL, 0));
    assert(ApiSetLive(editor, sibling, link, NULL, 0));
}

static void CopyFixtureRestack(HfMod* editor, uint32_t target, uint32_t custom, const HfField* standard, const HfField* link)
{
    int savedConflicts = g_fieldConflicts;
    HfMod writer = {0};
    strcpy(writer.id, "fixture.lower");
    writer.log = INVALID_HANDLE_VALUE;
    Projectile* p = &g_projectiles[target - PRJ_VANILLA];
    HfValue lower = {HF_TYPE_I32, 54, 0};
    assert(!ApiSetField(&writer, target, standard, &lower));
    CopyFixtureSet(editor, target, standard, 88);
    EditsForget(editor);
    assert(p->damageEdit.mask && p->damageEdit.row[1] == 54);
    EditsForget(&writer);
    uint32_t stock = 4;
    assert(!p->damageEdit.mask && !memcmp(p->row + PRJ_DAMAGE_AT, &stock, 4));

    CopyFixtureSet(&writer, target, link, custom);
    CopyFixtureSet(editor, target, link, stock);
    assert(ApiSetLive(editor, target, link, NULL, 0));
    assert(!memcmp(p->row + PRJ_DAMAGE_AT, &custom, 4));
    EditsForget(&writer);
    assert(!memcmp(p->row + PRJ_DAMAGE_AT, &stock, 4));
    /* A reset can expose a lower mod's still-hidden type instead of the donor's empty slot. */
    HfField second = {"ProjectileDamage", kCopyDamage.layout, 52, 4, HF_TYPE_U32, 0};
    g_copyFixtureDonors[0][11] = kRefStatuses[0];
    CopyFixtureSet(&writer, target, &second, kRefStatuses[1]);
    CopyFixtureSet(editor, target, &second, kRefStatuses[2]);
    g_copyFixtureDonors[0][11] = 0;
    CopyRefreshDonor(4, (const uint8_t*)g_copyFixtureDonors[0]);
    assert(ApiSetLive(editor, target, &second, NULL, 0) && !CopyFixtureRead(editor, target, &second));
    g_copyFixtureDonors[0][11] = kRefStatuses[0];
    CopyRefreshDonor(4, (const uint8_t*)g_copyFixtureDonors[0]);
    assert(CopyFixtureRead(editor, target, &second) == kRefStatuses[1]);
    EditsForget(&writer);
    g_copyFixtureDonors[0][11] = 0;
    /* These overlaps are intentional; leave the next fixture its original count. */
    assert(g_fieldConflicts == savedConflicts + 3);
    g_fieldConflicts = savedConflicts;
}

static void CopyFixtureStats(HfMod* editor, uint32_t target, const HfField* standard)
{
    HfMod writer = {0};
    strcpy(writer.id, "fixture.stats");
    writer.log = INVALID_HANDLE_VALUE;
    HfField durable = {"DamageInfo", 25480438u, 8, 4, HF_TYPE_I32, 0};
    CopyDamage* damage = &g_projectiles[target - PRJ_VANILLA].damageEdit;
    TxnStat stat = {0}, *saved = g_txn.stats;
    strcpy(stat.edit.kind, "DamageInfo");
    stat.edit.record = 4; stat.edit.offset = 8; stat.edit.value = 34;
    stat.at = (uintptr_t)&g_copyFixtureDonors[0][2];
    TxnMod* txn = &g_txn.mods[0];
    assert(!g_statCount && !g_txn.fieldCount && !g_txn.statCount && !g_txn.modCount);
    *txn = (TxnMod){0};
    strcpy(txn->id, writer.id);
    txn->mod = &writer;
    txn->action = TXN_ADD;
    g_txn.stats = &stat;
    g_txn.modCount = g_txn.statCount = 1;
    CopyFixtureSet(editor, target, standard, 88);
    AcquireSRWLockExclusive(&g_fieldsLock);
    AcquireSRWLockExclusive(&g_statsLock);
    TxnStatsApply();
    assert(g_copyFixtureDonors[0][2] == 34 && damage->row[2] == 34 && damage->row[1] == 88);
    txn->action = TXN_REMOVE; txn->old = &writer;
    g_txn.statCount = g_txn.fieldCount = 0;
    TxnStatsApply();
    assert(g_copyFixtureDonors[0][2] == 2 && damage->row[2] == 2);
    g_txn.fieldCount = 0;
    ReleaseSRWLockExclusive(&g_statsLock);
    ReleaseSRWLockExclusive(&g_fieldsLock);

    CopyFixtureSet(editor, 4, &durable, 40);
    g_copyFixtureDonors[0][3] = 73;
    AcquireSRWLockExclusive(&g_fieldsLock);
    AcquireSRWLockExclusive(&g_statsLock);
    txn->action = TXN_ADD; g_txn.statCount = 1;
    TxnStatsApply();
    assert(g_copyFixtureDonors[0][2] == 40 && damage->row[2] == 40 && damage->row[3] == 3);
    txn->action = TXN_REMOVE; g_txn.statCount = g_txn.fieldCount = 0;
    TxnStatsApply();
    assert(damage->row[2] == 40 && damage->row[3] == 3);
    ReleaseSRWLockExclusive(&g_statsLock);
    ReleaseSRWLockExclusive(&g_fieldsLock);
    g_copyFixtureDonors[0][3] = 3;
    assert(ApiSetLive(editor, 4, &durable, NULL, 0) && damage->row[2] == 2);

    g_copyFixtureDonors[0][3] = 73;
    AcquireSRWLockExclusive(&g_fieldsLock);
    AcquireSRWLockExclusive(&g_statsLock);
    txn->action = TXN_ADD; g_txn.statCount = 1; g_txn.fieldCount = 0;
    stat.edit.hasExpect = 1; stat.edit.expect = 99;
    TxnStatsApply();
    assert(txn->refused == 1 && g_copyFixtureDonors[0][2] == 2 && damage->row[3] == 3);
    ReleaseSRWLockExclusive(&g_statsLock);
    ReleaseSRWLockExclusive(&g_fieldsLock);
    g_copyFixtureDonors[0][3] = 3;
    g_txn.stats = saved;
    g_txn.modCount = g_txn.fieldCount = g_txn.statCount = g_statCount = 0;
    assert(ApiSetLive(editor, target, standard, NULL, 0));
}

static void CopyFixtureResetRefused(HfMod* editor, uint32_t target, uint32_t custom, const HfField* standard, const HfField* link)
{
    HfField impact = {"ProjectileSettings", 25480438u, PRJ_IMPACT_AT, 4, HF_TYPE_U32, 0};
    HfField expiry = {"ProjectileSettings", 25480438u, PRJ_EXPIRY_AT, 4, HF_TYPE_U32, 0};
    g_projectileState = 0;
    assert(!ApiSetLive(editor, target, standard, NULL, HF_LIVE_BASE));
    assert(!ApiSetLive(editor, target, link, NULL, HF_LIVE_BASE));
    assert(!ApiSetLive(editor, target, &impact, NULL, HF_LIVE_BASE));
    assert(!ApiSetLive(editor, target, &expiry, NULL, HF_LIVE_BASE));
    g_projectileState = 1;
    assert(!ApiSetLive(editor, target + 2, &expiry, NULL, HF_LIVE_BASE));
    assert(ApiSetLive(editor, target, &impact, NULL, HF_LIVE_BASE));
    assert(ApiSetLive(editor, target, &expiry, NULL, HF_LIVE_BASE));
    assert(ApiSetLive(editor, target, standard, NULL, HF_LIVE_BASE));
    assert(ApiSetLive(editor, target, link, NULL, HF_LIVE_BASE));

    uint8_t* row = g_projectiles[target - PRJ_VANILLA].row;
    uint32_t original = 7, other = 9, zero = 0;
    memcpy(row + PRJ_IMPACT_AT, &original, 4);
    memcpy(row + PRJ_EXPIRY_AT, &original, 4);
    CopyFixtureSet(editor, target, &impact, 0);
    CopyFixtureSet(editor, target, &expiry, 0);
    memcpy(row + PRJ_IMPACT_AT, &other, 4);
    assert(!ApiSetLive(editor, target, &impact, NULL, HF_LIVE_BASE));
    assert(CopyFixtureRead(editor, target, &impact) == 9);
    memcpy(row + PRJ_IMPACT_AT, &zero, 4);
    assert(ApiSetLive(editor, target, &impact, NULL, HF_LIVE_BASE));
    assert(ApiSetLive(editor, target, &expiry, NULL, HF_LIVE_BASE));
    assert(CopyFixtureRead(editor, target, &impact) == 7 && CopyFixtureRead(editor, target, &expiry) == 7);

    CopyFixtureSet(editor, target, link, custom);
    g_copyFixtureUnreadable = 1;
    assert(!ApiSetLive(editor, target, link, NULL, HF_LIVE_BASE));
    assert(CopyFixtureRead(editor, target, link) == custom);
    g_copyFixtureUnreadable = 0;
    assert(ApiSetLive(editor, target, link, NULL, HF_LIVE_BASE));
    assert(CopyFixtureRead(editor, target, link) == 4);

    CopyFixtureSet(editor, target, standard, 88);
    g_copyFixtureUnreadable = 1;
    assert(!ApiSetLive(editor, target, standard, NULL, HF_LIVE_BASE));
    assert(CopyFixtureRead(editor, target, standard) == 88);
    g_copyFixtureUnreadable = 0;
    assert(ApiSetLive(editor, target, standard, NULL, HF_LIVE_BASE));
    assert(CopyFixtureRead(editor, target, standard) == 1);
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
    CopyFixtureReadIsPure(&editor, target, &standard);
    CopyFixtureDonorWrites(&editor, target, sibling, custom, &standard, &link);
    CopyFixtureRestack(&editor, target, custom, &standard, &link);
    CopyFixtureStats(&editor, target, &standard);
    CopyFixtureResetRefused(&editor, target, custom, &standard, &link);
    assert(!memcmp(before, g_copyFixtureDonors, sizeof before));
    free(g_damageTable); g_damageTable = NULL; g_tableRow = EditorTableRowOf;
    g_projectileCount = g_projectilesIn = 0; g_projectileState = 0;
    memset(g_projectiles + start, 0, 2 * sizeof *g_projectiles);
}

static void CopiedProjectileFieldsFixture(void)
{
    CopiedProjectileFieldsSession(0, DMG_VANILLA);
    CopiedProjectileFieldsSession(3, DMG_VANILLA + 15);
}
