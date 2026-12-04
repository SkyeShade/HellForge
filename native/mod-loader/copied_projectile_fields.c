/* The editor addresses linked damage by projectile, not by a damage ID which other projectiles may also use. */
/* A projectile, damage or stratagem row by its type (the row's first u32). */
static uintptr_t TypedRowOf(uintptr_t game, int projectile, int damage, uint64_t id, int* ready)
{
    if (game == 0 || ((projectile || damage) ? !g_fired[HF_EVENT_PROJECTILES_READY] : g_stratagemState == 0)) { *ready = 0; return 0; }
    uint64_t count = 0;
    uintptr_t table = TypedTable(game, projectile, damage, &count);
    uintptr_t row = 0;
    uint32_t type = 0;
    if (id == 0 || id >= count || SafeRead(table + id * 8, &row, 8) || row == 0 || SafeRead(row, &type, 4) || type != id) return 0;
    return row;
}

static const SdkComponent kCopyDamage = {"ProjectileDamage", "ProjectileDamage", 25480438u, DMG_ROW,
    kSdkFieldsDamageInfo + 1, (int)(sizeof kSdkFieldsDamageInfo / sizeof *kSdkFieldsDamageInfo) - 1, 1, -1};
static const SdkComponent kCopyLink = {"CopiedProjectileLink", "CopiedProjectileLink", 25480438u, PRJ_ROW,
    kSdkFieldsProjectileSettings + 8, 1, 1, -1};

static Projectile* EditedProjectile(uint64_t id)
{
    if (id < PRJ_VANILLA || id >= PRJ_VANILLA + g_projectilesIn || !ApiProjectileRow((uint32_t)id)) return NULL;
    return &g_projectiles[id - PRJ_VANILLA];
}

static uint32_t PrivateDamageId(const Projectile* p)
{
    return DMG_VANILLA + DMG_MAX_NEW + p->type - PRJ_VANILLA;
}

static uint32_t CopySource(Projectile* p)
{
    uint32_t current;
    memcpy(&current, p->row + PRJ_DAMAGE_AT, 4);
    return current == PrivateDamageId(p) ? p->damageSource : current;
}

static uintptr_t (*g_tableRow)(const char*, uint64_t, int*);

static uintptr_t CopyDamageSourceRow(Projectile* p, uint32_t source, int* ready)
{
    if (source == PrivateDamageId(p)) return 0;
    return g_tableRow("DamageInfo", source, ready);
}

static uintptr_t CopyEditorRow(const SdkComponent* c, uint64_t id, int* ready)
{
    Projectile* p = EditedProjectile(id);
    if (!p) { *ready = g_projectileState != 0; return 0; }
    p->damageSource = CopySource(p);
    if (c == &kCopyLink)
    {
        memcpy(p->linkView + PRJ_DAMAGE_AT, &p->damageSource, 4);
        return (uintptr_t)p->linkView;
    }
    const uint32_t* donor = (const uint32_t*)CopyDamageSourceRow(p, p->damageSource, ready);
    if (!donor || !g_damageTable) return 0;
    CopyDamageBuild(&p->damageEdit, donor, PrivateDamageId(p));
    return (uintptr_t)p->damageEdit.row;
}

static void CopyPublish(Projectile* p)
{
    uint32_t own = PrivateDamageId(p);
    uint32_t link = CopyDamageId(&p->damageEdit, p->damageSource, own);
    if (p->damageEdit.mask)
    {
        uintptr_t view = (uintptr_t)p->damageEdit.row;
        memcpy(g_damageTable + (size_t)own * 8, &view, sizeof view);
        MemoryBarrier();
    }
    memcpy(p->row + PRJ_DAMAGE_AT, &link, sizeof link);
}

static void CopyFieldChanged(const FieldEdit* e, const uint8_t* bytes, int restore)
{
    if (e->component != &kCopyDamage && e->component != &kCopyLink) return;
    Projectile* p = EditedProjectile(e->entity);
    if (!p) return;
    uint32_t bits;
    memcpy(&bits, bytes, sizeof bits);
    if (e->component == &kCopyLink)
    {
        int ready = 1;
        const uint32_t* source = (const uint32_t*)CopyDamageSourceRow(p, bits, &ready);
        if (!source) return;
        p->damageSource = bits;
        CopyDamageBuild(&p->damageEdit, source, PrivateDamageId(p));
    }
    else if (restore)
    {
        CopyDamageReset(&p->damageEdit, e->field->offset);
        int ready = 1;
        const uint32_t* source = (const uint32_t*)CopyDamageSourceRow(p, p->damageSource, &ready);
        if (source) CopyDamageBuild(&p->damageEdit, source, PrivateDamageId(p));
    }
    else CopyDamageSet(&p->damageEdit, e->field->offset, bits);
    CopyPublish(p);
}

static uintptr_t TableRowOf(const char* component, uint64_t id, int* ready);

/* The table row lookup edits use; the native fixture replaces it. */
static uintptr_t EditorTableRowOf(const char* component, uint64_t id, int* ready)
{
    *ready = 1;
    if (!strcmp(component, kCopyDamage.name)) return CopyEditorRow(&kCopyDamage, id, ready);
    if (!strcmp(component, kCopyLink.name)) return CopyEditorRow(&kCopyLink, id, ready);
    return TableRowOf(component, id, ready);
}
