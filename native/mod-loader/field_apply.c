/* Validation and writing of a reviewed field record. Included by fields.c. */

/* Whether the bytes at `at` hold the value a Local Stats edit wrote at boot (the editors' saved change): a Lua or code
 * mod's live edit stays under it while they do. */
static int SavedEditorValue(uintptr_t at, uint32_t size)
{
    if (size != 1 && size != 4) return 0;
    for (int i = 0; i < g_statCount; i++)
        if (g_stats[i].applied && g_stats[i].address == at && IsLocalStats(g_stats[i].mod))
        {
            uint32_t now = 0;
            return !SafeRead(at, &now, size) && memcmp(&now, &g_stats[i].value, size) == 0;
        }
    return 0;
}

/* Why an edit has no record to change (EditRecord gave none). */
static const char* NoRecordReason(const FieldEdit* e)
{
    if (e->table) return "its table has no such row";
    return e->vanilla ? "it has no such record, or shares it with other entities (stats mods change shared records)" : "the entity has no record of its own";
}

/* EDIT_COPY's bytes: the entity's it copies from; 1 if refused (logged). */
static int CopiedBytes(FieldEdit* e, uint8_t* bytes)
{
    int waiting = 0;
    const uint8_t* source = EditRecord(e, e->from, 1, &waiting);
    if (source == NULL) { EditFailed(e, "the entity it copies from has no such record"); return 1; }
    memcpy(bytes, source + e->field->offset, e->field->size);
    return 0;
}

/* EDIT_SET's bytes: its value, when what it names may be named; 1 if not applied (logged, or waiting for packages). */
static int SetBytes(FieldEdit* e, const uint8_t* at, uint8_t* bytes)
{
    /* a reference is checked on the game's own rows and records (a mod mounting its own entities on its own
     * vehicle names what it registered) */
    if (e->field->ref != REF_NONE && !((e->field->ref == REF_MOUNT || e->field->ref == REF_PICKUP) && !e->vanilla) && RefEdit(e, at) != REF_OK) return 1;
    uint64_t named = 0;
    if (e->field->size == 8) memcpy(&named, e->value, 8);
    if (named != 0 && RefusedEntity(named))
    {
        EditFailed(e, "it names an entity a mod added that was not registered (see the mod's log); the field keeps its value");
        return 1;
    }
    memcpy(bytes, e->value, e->field->size);
    return 0;
}

/* EDIT_TAG's bytes: the tag list (ending in 0) with the tag added or removed; 1 if refused (logged). */
static int TaggedBytes(FieldEdit* e, uint8_t* bytes)
{
    uint32_t count = e->field->size / 8;
    uint64_t tag, current;
    memcpy(&tag, e->value, 8);
    uint32_t n = 0, found = count;
    for (; n < count; n++)
    {
        memcpy(&current, bytes + n * 8, 8);
        if (current == 0) break;
        if (current == tag) found = n;
    }
    if (e->present && found == count)
    {
        if (n == count) { EditFailed(e, "the tag list is full"); return 1; }
        memcpy(bytes + n * 8, &tag, 8);
    }
    else if (!e->present && found != count)
    {
        memmove(bytes + found * 8, bytes + (found + 1) * 8, (size_t)(count - found - 1) * 8);
        memset(bytes + (count - 1) * 8, 0, 8);
    }
    return 0;
}

/* The field's new bytes, worked out in `bytes` (its bytes now); 1 if not applied. */
static int EditBytes(FieldEdit* e, const uint8_t* at, uint8_t* bytes)
{
    if (e->kind == EDIT_COPY) return CopiedBytes(e, bytes);
    if (e->kind == EDIT_SET) return SetBytes(e, at, bytes);
    return TaggedBytes(e, bytes);
}

/* After a write, what follows the record's change elsewhere: was holds the field's first wasSize bytes from before. */
static void EditWritten(const FieldEdit* e, const uint8_t* record, const uint8_t* was, size_t wasSize, const uint8_t* bytes)
{
    /* the game's own difficulty table (no level 11): every copy that held the same bytes */
    if (e->table && !strcmp(e->component->component, "DifficultySettings") && e->field->size <= wasSize)
        DifficultyMirror((uintptr_t)record, e->field->offset, was, bytes, e->field->size);
    /* a weapon's projectile changed live (the editor's swap): this machine's own, for co-op's shots (shots.c) */
    if (!e->table && e->field->size == 4 && ShotsSlotOf(e->component->component, e->field->offset) >= 0)
    {
        uint32_t now;
        memcpy(&now, bytes, 4);
        uint32_t before;
        memcpy(&before, was, 4);
        ShotsNoteLocal(e->entity, ShotsSlotOf(e->component->component, e->field->offset), before, now);
    }
}

static int MatchesEditBytes(uintptr_t at, const uint8_t* bytes, uint32_t size)
{
    uint8_t readback[FIELD_BEFORE];
    return size <= sizeof readback && !SafeRead(at, readback, size) && !memcmp(readback, bytes, size);
}

/* Copied fields use a view; only the completed edit publishes it. A restack publishes its winner once. */
static int WriteEditValue(FieldEdit* e, uint8_t* record, const uint8_t* bytes, int restacking)
{
    uint8_t* at = record + e->field->offset;
    if (CopyField(e))
    {
        if (!restacking && !CopyFieldChanged(e, bytes, 0, COPY_ASSIGN)) { EditFailed(e, "missing damage source or gap in copied status slots"); return 0; }
        memcpy(at, bytes, e->field->size);
        return 1;
    }
    if (!memcmp(bytes, at, e->field->size)) return 1;
    if (ApiWrite((uintptr_t)at, bytes, e->field->size)) { EditFailed(e, "its record could not be written"); return 0; }
    if (CopySettingField(e) && !MatchesEditBytes((uintptr_t)at, bytes, e->field->size))
    { EditFailed(e, "its record did not keep the value"); return 0; }
    if (!restacking && CopyDonorField(e) && MatchesEditBytes((uintptr_t)at, bytes, e->field->size)) CopyDonorWritten(e, record);
    return 1;
}

static int ApplyEditRecord(FieldEdit* e, uint8_t* record, int restacking)
{
    uint8_t* at = record + e->field->offset;
    e->address = (uintptr_t)at;
    uint8_t bytes[1024], was[8];
    if (e->field->size > sizeof bytes) { EditFailed(e, "the field is larger than HellForge edits"); return 0; }
    memcpy(bytes, at, e->field->size);
    memcpy(was, at, e->field->size < sizeof was ? e->field->size : sizeof was);
    /* under a value Local Stats saved (not written; its original is taken when it does apply) */
    if (e->live && ModRank(e->mod) < RANK_EDITOR && SavedEditorValue((uintptr_t)at, e->field->size)) { e->failed = 0; return 0; }
    if (e->live && !e->hasOriginal && e->field->size <= sizeof e->original) { memcpy(e->original, at, e->field->size); e->hasOriginal = 1; }
    if (!e->live && !e->hasBefore && e->field->size <= sizeof e->before) { memcpy(e->before, at, e->field->size); e->hasBefore = 1; }
    if (EditBytes(e, at, bytes)) return 0;
    /* the spawn director's rows: a composition's squad within the queue's capacity, its ranges in order (director.c) */
    const char* refused = e->table ? DirectorRefuses(e->component->component, (uintptr_t)record, e->field->offset, bytes, e->field->size) : NULL;
    if (refused != NULL) { EditFailed(e, refused); return 0; }
    if (!WriteEditValue(e, record, bytes, restacking)) return 0;
    EditWritten(e, record, was, sizeof was, bytes);
    e->failed = 0;
    return 1;
}

static void ApplyEdit(FieldEdit* e)
{
    int waiting = 0;
    uint8_t* record = EditRecord(e, e->entity, 0, &waiting);
    if (waiting) { e->waiting = 1; g_editsWaiting = 1; return; }
    e->waiting = 0;
    if (record == NULL) { EditFailed(e, NoRecordReason(e)); return; }
    ApplyEditRecord(e, record, 0);
}
