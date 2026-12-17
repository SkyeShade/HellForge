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
    kSdkFieldsProjectileSettings + 9, 1, 1, -1};

static Projectile* EditedProjectile(uint64_t id)
{
    if (id < PRJ_VANILLA || id >= PRJ_VANILLA + g_projectilesIn || !ApiProjectileRow((uint32_t)id)) return NULL;
    return &g_projectiles[id - PRJ_VANILLA];
}

static uint32_t PrivateDamageId(const Projectile* p)
{
    return DMG_VANILLA + DMG_MAX_NEW + p->type - PRJ_VANILLA;
}

static uint32_t CopyLinkedDamage(const Projectile* p)
{
    uint32_t current;
    memcpy(&current, p->row + PRJ_DAMAGE_AT, 4);
    return current;
}

static uint32_t CopySource(const Projectile* p)
{
    uint32_t current = CopyLinkedDamage(p);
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
    uint32_t source = CopySource(p);
    if (c == &kCopyLink)
    {
        memcpy(p->linkView + PRJ_DAMAGE_AT, &source, 4);
        return (uintptr_t)p->linkView;
    }
    if (!g_damageTable) return 0;
    int published = p->damageEdit.mask && CopyLinkedDamage(p) == PrivateDamageId(p);
    uintptr_t row = published ? (uintptr_t)p->damageEdit.row : CopyDamageSourceRow(p, source, ready);
    if (!row || SafeRead(row, p->damageView, sizeof p->damageView)) return 0;
    return (uintptr_t)p->damageView;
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

static int CopyField(const FieldEdit* e)
{
    return e->component == &kCopyDamage || e->component == &kCopyLink;
}

static int CopySettingField(const FieldEdit* e)
{
    return e->entity >= PRJ_VANILLA && e->entity < PRJ_VANILLA + PRJ_MAX_NEW &&
        !strcmp(e->component->component, "ProjectileSettings");
}

static int CopyDonorField(const FieldEdit* e)
{
    return e->table && !strcmp(e->component->component, "DamageInfo");
}

/* Refresh inheriting copies only after a named write to the donor, not when the editor reads its view. */
static void CopyRefreshDonor(uint64_t donor, const uint8_t* record)
{
    if (!g_damageTable) return;
    uint32_t source[DMG_ROW / 4];
    int read = 0;
    for (uint32_t i = 0; i < g_projectilesIn; i++)
    {
        Projectile* p = &g_projectiles[i];
        if (!p->damageEdit.mask || p->damageSource != donor || !p->row || LiveTomb(LC_PROJECTILE, i) ||
            CopyLinkedDamage(p) != PrivateDamageId(p)) continue;
        if (!read && SafeRead((uintptr_t)record, source, sizeof source)) return;
        read = 1;
        CopyDamageBuild(&p->damageEdit, source, PrivateDamageId(p));
        CopyPublish(p);
    }
}

static void CopyDonorWritten(const FieldEdit* e, const uint8_t* record)
{
    if (CopyDonorField(e)) CopyRefreshDonor(e->entity, record);
}

static int CopyReadDonor(Projectile* p, uint32_t donor, uint32_t* out)
{
    int ready = 1;
    uintptr_t at = CopyDamageSourceRow(p, donor, &ready);
    return at && !SafeRead(at, out, DMG_ROW);
}

typedef enum { COPY_ASSIGN, COPY_RESET, COPY_UNLOAD } CopyAction;

/* A donor may have hidden several slots. Removing an override can reveal a lower mod's
 * hidden type, but must not hide a previously visible slot. */
static int CopyStatusAllowed(Projectile* p, const FieldEdit* e, CopyAction action, uint32_t bits,
    uint32_t hidden, const uint32_t* source)
{
    if (!hidden || action == COPY_UNLOAD) return 1;
    if (e->component == &kCopyLink) return 0;
    if (e->field->ref != REF_STATUS) return 1;
    if (action == COPY_ASSIGN && bits) return 0;
    CopyDamage before = p->damageEdit;
    return !(hidden & ~CopyDamageBuild(&before, source, PrivateDamageId(p)));
}

/* Validate the resulting row before changing either the link or the override mask. Unloading a
 * layer cannot be refused: the same projection as an external donor refresh hides any orphan. */
static int CopyFieldChanged(const FieldEdit* e, const uint8_t* bytes, int restore, CopyAction action)
{
    if (!g_damageTable) return 0;
    Projectile* p = EditedProjectile(e->entity);
    if (!p) return 0;
    uint32_t bits = 0;
    if (!restore) memcpy(&bits, bytes, sizeof bits);
    int link = e->component == &kCopyLink;
    uint32_t donor = link ? (restore ? p->damageDefault : bits) : CopySource(p);
    uint32_t source[DMG_ROW / 4];
    if (!CopyReadDonor(p, donor, source)) return 0;
    CopyDamage next = p->damageEdit;
    if (!link)
    {
        if (restore) CopyDamageReset(&next, e->field->offset);
        else if (!CopyDamageSet(&next, e->field->offset, bits)) return 0;
    }
    uint32_t hidden = CopyDamageBuild(&next, source, PrivateDamageId(p));
    if (!CopyStatusAllowed(p, e, action, bits, hidden, source)) return 0;
    p->damageSource = donor;
    p->damageEdit = next;
    CopyPublish(p);
    return 1;
}

static int CopyResetReady(const FieldEdit* e)
{
    Projectile* p = EditedProjectile(e->entity);
    uint32_t source[DMG_ROW / 4];
    return p && g_damageTable && CopyReadDonor(p, CopySource(p), source);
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
