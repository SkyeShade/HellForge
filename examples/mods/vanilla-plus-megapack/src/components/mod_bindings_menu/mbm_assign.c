/* Mod Bindings Menu: registration (the bindings backend's attach; the Lua's register_binding) and the reservations of
 * automatic actions (the Lua's src/assignments.lua).
 *
 * Automatic bindings keep their native action across sessions, because the game saves each action's keys under the
 * action's name. A new id takes a free automatic action, else the action of the binding absent longest once its
 * reservation ended (it missed 30 sessions that count; its keys are then cleared), else it becomes an extended binding.
 * Slot 2, the v1 third-party slot, belongs to one id across sessions (its owner). A session counts from the first time
 * a binding asks for an automatic action or slot 2 in it. Saved in the pack's settings file, [mod_bindings_menu]:
 *   session = <n>                                   the last session that counted
 *   auto.<group>:<action> = <seen> <id>             an automatic action's holder and the last session it registered
 *   action.<group>:<action> = cleared <s> found <h> left <h> | clear    the sweep's mark (mbm_sweep.c)
 *   slot.2 = <seen> <id>                            the shared slot's owner
 * (The Lua's ModBindingsMenu.assignments held the same records as lines; the core reads settings by key, hence one key
 * per action.) Changes are written from the frame after the build check, as the Lua's flush; the core saves the file. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "mbm.h"
#include "mbm_overflow.h"
#include "mbm_registry_query.h"
#include "mbm_external_v1.h"
#include "../../core/vpm_core.h"

#define MBM_EXPIRY_SESSIONS 30
#define MBM_SHARED_SLOT 2u
#define MBM_REASON_RESERVED "no free binding action; the others are reserved by mods not loaded this session"
#define MBM_REASON_FULL "all 29 automatic binding actions in use"
#define MBM_EXTENDED_CODE 0u
#define MBM_REFUSED_CODE UINT32_MAX

typedef struct MbmHolder { int present; uint32_t seen; char id[MBM_ID_SIZE]; } MbmHolder;
typedef struct MbmMark { int kind; uint32_t cleared, found, left; } MbmMark; /* kind: 0 none, 1 cleared, 2 clear */

static struct
{
    int loaded, counted, dirty;
    uint32_t saved, session;
    MbmHolder holders[MBM_ACTIONS]; /* automatic actions only (index 7 ..) */
    MbmMark marks[MBM_ACTIONS];
    MbmHolder owner;                /* slot 2 */
} s_book;

void mbm_assign_reset(void) { memset(&s_book, 0, sizeof s_book); }
int mbm_assign_dirty(void) { return s_book.dirty; }

static void MbmActionKey(char* key, size_t size, const char* prefix, int index)
{
    snprintf(key, size, "%s.%u:%u", prefix, mbm_dormant[index].group, mbm_dormant[index].action);
}

/* "<seen> <id>" */
static int MbmParseHolder(const char* text, MbmHolder* out)
{
    char* end = NULL;
    unsigned long seen = text != NULL ? strtoul(text, &end, 10) : 0;
    if (text == NULL || end == text || *end != ' ' || end[1] == 0 || strlen(end + 1) >= MBM_ID_SIZE) return 0;
    out->present = 1;
    out->seen = (uint32_t)seen;
    snprintf(out->id, sizeof out->id, "%s", end + 1);
    return 1;
}

static void MbmParseMark(const char* text, MbmMark* out)
{
    unsigned cleared, found, left;
    char tail;
    if (text == NULL) return;
    if (strcmp(text, "clear") == 0) out->kind = 2;
    else if (sscanf(text, "cleared %u found %x left %x%c", &cleared, &found, &left, &tail) == 3)
        *out = (MbmMark){1, cleared, found, left};
}

/* An id holding two automatic actions (an edited file) keeps the one it registered on last. */
static void MbmDropDuplicates(void)
{
    for (int i = MBM_SLOTS; i < MBM_ACTIONS; i++)
        for (int j = MBM_SLOTS; j < i; j++)
        {
            MbmHolder* a = &s_book.holders[i];
            MbmHolder* b = &s_book.holders[j];
            if (!a->present || !b->present || strcmp(a->id, b->id) != 0) continue;
            if (a->seen >= b->seen) b->present = 0;
            else a->present = 0;
        }
}

/* Loads the reservations once per session, which gives the session its number. */
static void MbmLoad(void)
{
    if (s_book.loaded) return;
    s_book.loaded = 1;
    char key[32];
    const char* session = vpm_setting(MBM_SECTION, "session");
    s_book.saved = session != NULL ? (uint32_t)strtoul(session, NULL, 10) : 0;
    for (int i = 0; i < MBM_ACTIONS; i++)
    {
        MbmActionKey(key, sizeof key, "auto", i);
        if (i >= MBM_SLOTS) (void)MbmParseHolder(vpm_setting(MBM_SECTION, key), &s_book.holders[i]);
        MbmActionKey(key, sizeof key, "action", i);
        MbmParseMark(vpm_setting(MBM_SECTION, key), &s_book.marks[i]);
    }
    (void)MbmParseHolder(vpm_setting(MBM_SECTION, "slot.2"), &s_book.owner);
    MbmDropDuplicates();
    s_book.session = s_book.saved + 1;
}

uint32_t mbm_session(void)
{
    MbmLoad();
    return s_book.session;
}

static void MbmPutHolder(const char* key, const MbmHolder* holder)
{
    char value[MBM_ID_SIZE + 16];
    snprintf(value, sizeof value, "%u %s", holder->seen, holder->id);
    vpm_setting_put(MBM_SECTION, key, holder->present ? value : NULL);
}

static void MbmPutMark(const char* key, const MbmMark* mark)
{
    char value[80];
    if (mark->kind == 1) snprintf(value, sizeof value, "cleared %u found %08x left %08x", mark->cleared, mark->found, mark->left);
    else snprintf(value, sizeof value, "clear");
    vpm_setting_put(MBM_SECTION, key, mark->kind != 0 ? value : NULL);
}

/* Writes the changed reservations into the settings (an unchanged value is no change there); the core saves. */
void mbm_assign_flush(void)
{
    char key[32], session[16];
    s_book.dirty = 0;
    snprintf(session, sizeof session, "%u", s_book.counted ? s_book.session : s_book.saved);
    vpm_setting_put(MBM_SECTION, "session", session);
    for (int i = 0; i < MBM_ACTIONS; i++)
    {
        MbmActionKey(key, sizeof key, "auto", i);
        if (i >= MBM_SLOTS) MbmPutHolder(key, &s_book.holders[i]);
        MbmActionKey(key, sizeof key, "action", i);
        MbmPutMark(key, &s_book.marks[i]);
    }
    MbmPutHolder("slot.2", &s_book.owner);
    vpm_settings_save_soon();
}

int mbm_mark(uint32_t code, uint32_t* found, uint32_t* left)
{
    int index = mbm_code_index(code);
    MbmLoad();
    if (index < 0) return 0;
    *found = s_book.marks[index].found;
    *left = s_book.marks[index].left;
    return s_book.marks[index].kind;
}

/* kind 1: cleared in this session (found and left); 3: the list the sweep left changed. */
void mbm_mark_set(uint32_t code, int kind, uint32_t found, uint32_t left)
{
    int index = mbm_code_index(code);
    if (index < 0) return;
    MbmLoad();
    MbmMark* mark = &s_book.marks[index];
    if (kind == 1) *mark = (MbmMark){1, s_book.session, found, left};
    else if (mark->left == left) return;
    else mark->left = left;
    s_book.dirty = 1;
}

static void MbmCountSession(void)
{
    if (s_book.counted) return;
    s_book.counted = 1;
    s_book.dirty = 1;
}

static int MbmExpired(uint32_t seen) { return (int64_t)s_book.session - (int64_t)seen - 1 >= MBM_EXPIRY_SESSIONS; }

static int MbmHolderOf(const char* id)
{
    for (int i = MBM_SLOTS; i < MBM_ACTIONS; i++)
        if (s_book.holders[i].present && strcmp(s_book.holders[i].id, id) == 0) return i;
    return -1;
}

/* Whether id holds an automatic reservation (kept native, never extended). */
static int MbmReserved(const char* id)
{
    MbmLoad();
    return MbmHolderOf(id) >= 0;
}

static int MbmFreeAction(void)
{
    for (int i = MBM_SLOTS; i < MBM_ACTIONS; i++)
        if (mbm.used[i] == NULL && !s_book.holders[i].present) return i;
    return -1;
}

/* The action of the binding absent longest, once its reservation has ended. */
static int MbmExpiredAction(void)
{
    int oldest = -1;
    for (int i = MBM_SLOTS; i < MBM_ACTIONS; i++)
    {
        const MbmHolder* h = &s_book.holders[i];
        if (!h->present || mbm.used[i] != NULL || !MbmExpired(h->seen)) continue;
        if (oldest < 0 || h->seen < s_book.holders[oldest].seen) oldest = i;
    }
    return oldest;
}

/* Gives action index to id; an expired binding that held it loses it, and its keys are cleared. */
static uint32_t MbmHandOver(const char* id, int index)
{
    MbmHolder* previous = &s_book.holders[index];
    if (previous->present)
    {
        vpm_log(mbm.self, "Native action %u:%u goes to %s: %s has not registered for %d sessions; its keys are cleared.",
            mbm_dormant[index].group, mbm_dormant[index].action, id, previous->id,
            (int)((int64_t)s_book.session - previous->seen - 1));
        s_book.marks[index] = (MbmMark){2, 0, 0, 0};
    }
    int own = MbmHolderOf(id);
    if (own >= 0) s_book.holders[own].present = 0;
    previous->present = 1;
    previous->seen = s_book.session;
    snprintf(previous->id, sizeof previous->id, "%s", id);
    s_book.dirty = 1;
    return mbm_code_at(index);
}

/* The automatic action for id, or 0 with *reason: reservations of mods not loaded, or every action in use. */
static uint32_t MbmAssignAction(const char* id, const char** reason)
{
    MbmLoad();
    MbmCountSession();
    int own = MbmHolderOf(id);
    if (own >= 0 && mbm.used[own] == NULL)
    {
        if (s_book.holders[own].seen != s_book.session)
        {
            s_book.holders[own].seen = s_book.session;
            s_book.dirty = 1;
        }
        return mbm_code_at(own);
    }
    int index = MbmFreeAction();
    if (index < 0) index = MbmExpiredAction();
    if (index >= 0) return MbmHandOver(id, index);
    *reason = MBM_REASON_FULL;
    for (int i = MBM_SLOTS; i < MBM_ACTIONS; i++)
        if (mbm.used[i] == NULL && s_book.holders[i].present) *reason = MBM_REASON_RESERVED;
    return 0;
}

/* Slot 2: its owner gets the slot's action; an id with an automatic reservation keeps it; any other id, while the
 * owner's reservation lasts, gets an automatic action; with no owner, or an expired one, the caller becomes the owner
 * (the expired owner's keys cleared). */
static uint32_t MbmAssignShared(const char* id, const char** reason)
{
    MbmLoad();
    MbmCountSession();
    MbmHolder* owner = &s_book.owner;
    int mine = owner->present && strcmp(owner->id, id) == 0;
    if (mine && mbm.used[1] == NULL)
    {
        if (owner->seen != s_book.session)
        {
            owner->seen = s_book.session;
            s_book.dirty = 1;
        }
        return mbm_code_at(1);
    }
    if (MbmHolderOf(id) >= 0 || mbm.used[1] != NULL || (owner->present && !mine && !MbmExpired(owner->seen)))
        return MbmAssignAction(id, reason);
    if (owner->present && !mine)
    {
        vpm_log(mbm.self, "Slot %u goes to %s: %s has not registered for %d sessions; its keys are cleared.",
            MBM_SHARED_SLOT, id, owner->id, (int)((int64_t)s_book.session - owner->seen - 1));
        s_book.marks[1] = (MbmMark){2, 0, 0, 0};
    }
    owner->present = 1;
    owner->seen = s_book.session;
    snprintf(owner->id, sizeof owner->id, "%s", id);
    s_book.dirty = 1;
    return mbm_code_at(1);
}

/* The native action for a registration, MBM_EXTENDED_CODE to make it extended, or MBM_REFUSED_CODE with *reason. A
 * binding never changes backend: an id the extended store knows stays extended, one with a reservation stays native.
 * Every registration may fall back to an extended binding (VpmBindingDef asks for no backend). */
static uint32_t MbmChooseAction(const char* id, uint32_t slot, const char** reason)
{
    uint32_t code;
    if (slot == MBM_SHARED_SLOT) code = MbmAssignShared(id, reason);
    else if (slot != 0)
    {
        if (mbm.used[slot - 1] != NULL) { *reason = "slot already in use"; return MBM_REFUSED_CODE; }
        return mbm_code_at((int)slot - 1);
    }
    else if (mbm_extended_known(id) && !MbmReserved(id)) return MBM_EXTENDED_CODE;
    else code = MbmAssignAction(id, reason);
    return code != 0 ? code : MBM_EXTENDED_CODE;
}

static int MbmValidId(const char* id)
{
    /* The settings reader treats a leading # or ; as a comment. */
    return id[0] != 0 && id[0] != '#' && id[0] != ';' && id[0] != ' ' &&
           strpbrk(id, "\t\r\n=") == NULL && id[strlen(id) - 1] != ' ';
}

/* The record's id, texts and slot from the definition; 0 with *reason when not usable. */
static int MbmDescribe(MbmRecord* r, VpmBinding* binding, const char** reason)
{
    const VpmBindingDef* def = vpm_binding_def(binding);
    VpmComponent* owner = vpm_binding_owner(binding);
    *reason = "invalid binding registration";
    if (snprintf(r->id, sizeof r->id, "%s.%s", vpm_def(owner)->id, def->id) >= (int)sizeof r->id || !MbmValidId(r->id)) return 0;
    if (def->slot > MBM_SLOTS || !mbm_display_text(def->label, 127, r->text, sizeof r->text)) return 0;
    *reason = "invalid binding category";
    if (def->category != NULL) return mbm_display_text(def->category, 64, r->category, sizeof r->category);
    if (!mbm_display_text(vpm_def(owner)->name, 64, r->category, sizeof r->category))
        snprintf(r->category, sizeof r->category, "%s", mbm.unnamed_text);
    return 1;
}

static void MbmAddNative(MbmRecord* r, uint32_t code)
{
    int index = mbm_code_index(code);
    r->slot = index < MBM_SLOTS ? r->requested : 0;
    r->code = code;
    r->group = (uint8_t)(code >> 16);
    r->action = (uint8_t)(code & 0xFFFFu);
    mbm.used[index] = r;
    int at = mbm.order_count++;
    while (at > 0 && mbm_code_index(mbm.order[at - 1]->code) > index)
    {
        mbm.order[at] = mbm.order[at - 1];
        at--;
    }
    mbm.order[at] = r;
    mbm.defaults_pending = 1;
    char slot[24] = "";
    if (r->slot != 0) snprintf(slot, sizeof slot, " (slot %u)", r->slot);
    vpm_log(mbm.self, "Registered %s on native action %u:%u%s under %s.", r->id, r->group, r->action, slot, r->category);
}

/* The bindings backend's attach: the binding's record (its data for down), or NULL when refused (it then answers -1:
 * the caller's fixed key). */
void* mbm_attach(VpmBinding* binding)
{
    if (mbm.record_count >= MBM_MAX_RECORDS)
    {
        vpm_log(mbm.self, "Cannot register %s: the menu holds %d bindings.", vpm_binding_def(binding)->id, MBM_MAX_RECORDS);
        return NULL;
    }
    MbmRecord* r = &mbm.records[mbm.record_count];
    memset(r, 0, sizeof *r);
    const char* reason = NULL;
    r->requested = vpm_binding_def(binding)->slot;
    uint32_t code = MbmDescribe(r, binding, &reason) ? MbmChooseAction(r->id, r->requested, &reason) : MBM_REFUSED_CODE;
    if (code == MBM_REFUSED_CODE)
    {
        vpm_log(mbm.self, "Cannot register %s: %s.", r->id[0] != 0 ? r->id : vpm_binding_def(binding)->id, reason);
        return NULL;
    }
    mbm.record_count++;
    r->binding = binding;
    r->swept_count = UINT32_MAX;
    r->epoch = -1;
    r->frame = MBM_NO_FRAME;
    if (code == MBM_EXTENDED_CODE) mbm_register_extended(r, "every native action is held");
    else MbmAddNative(r, code);
    mbm.revision++;
    return r;
}

/* Expose only accepted records from the author's existing backend. A stale
 * registration stays in the backend for reservation purposes, but cannot
 * be reported as active after its owner stops. */
int vpm_mbm_registry_query(const char *id, VpmMbmRegistryInfo *out)
{
    if (out == NULL) return 0;
    *out = (VpmMbmRegistryInfo){0};
    if (id == NULL || id[0] == 0 || !mbm.ready || !vpm_running(mbm.self)) return 0;
    for (int i = 0; i < mbm.record_count; ++i)
    {
        const MbmRecord *r = &mbm.records[i];
        if (strcmp(r->id, id) != 0) continue;
        if (r->binding != NULL) {
            if (!vpm_running(vpm_binding_owner(r->binding))) continue;
        } else if (!r->session_external && !vpm_core_alive(r->external_owner, r->external_generation)) continue;
        *out = (VpmMbmRegistryInfo){mbm.revision, r->slot, r->extended != 0};
        return 1;
    }
    return 0;
}

static int RegisterNative(VpmComponent *owner, int session_external, const char *id,
    const char *label, uint32_t label_id, const char *category, uint32_t slot, uint32_t mode, const char **error)
{
    const char *ignored;
    if (!error) error = &ignored;
    *error = "invalid or unavailable binding owner";
    int known = 0;
    for (int i = 0; owner && i < vpm_component_count(); ++i)
        if (vpm_component_at(i) == owner) { known = 1; break; }
    if ((!session_external && (!known || !vpm_running(owner))) || !vpm_running(mbm.self)) return 0;
    *error = "invalid native binding registration";
    if (!id || (!label && !label_id) || strlen(id) >= MBM_ID_SIZE || slot > MBM_SLOTS) return 0;
    if (!MbmValidId(id)) {
        *error = "binding ID cannot be saved in the settings file";
        return 0;
    }
    for (int i = 0; i < vpm_component_count(); ++i) {
        const char *prefix = vpm_def(vpm_component_at(i))->id;
        size_t n = strlen(prefix);
        if (strncmp(id, prefix, n) == 0 && id[n] == '.') {
            *error = "binding id is reserved for the component registry";
            return 0;
        }
    }
    MbmRecord row = {0};
    snprintf(row.id, sizeof row.id, "%s", id);
    row.label_id = label ? 0 : label_id;
    if ((label && !mbm_display_text(label, 127, row.text, sizeof row.text)) ||
        !mbm_display_text(category ? category : "MODS", 64, row.category, sizeof row.category)) return 0;
    for (int i = 0; i < mbm.record_count; ++i) {
        MbmRecord *r = &mbm.records[i];
        if (strcmp(r->id, id) != 0) continue;
        if (session_external && mode == 2) { *error = "binding id is already registered natively"; return 0; }
        if (r->binding || r->session_external != session_external || r->external_owner != owner || r->requested != slot ||
            r->label_id != row.label_id || strcmp(r->text, row.text) || (!session_external && strcmp(r->category, row.category))) {
            *error = "binding id is already registered";
            return 0;
        }
        r->external_generation = owner ? owner->generation : 0;
        *error = NULL;
        return 1;
    }
    if (session_external && mbm_overflow_known(id) && (mode == 1 || slot)) {
        *error = "binding id is already registered in overflow"; return 0;
    }
    int overflow_allowed = session_external && mode != 1 && slot == 0 && label != NULL;
    uint32_t saved_key;
    int saved_overflow = overflow_allowed && mbm_overflow_parse_key(
        vpm_setting("mod_bindings_menu.overflow",id),&saved_key);
    if (session_external && mode == 2 && !overflow_allowed) {
        *error = "keyboard overflow requires a text label and automatic slot"; return 0;
    }
    /* An automatic registration can use an available native slot while F4 is off.
     * Leave the saved F4 value, including an explicit clear, for when F4 returns. */
    if (overflow_allowed && (mode == 2 || mbm_overflow_known(id) || (saved_overflow && mbm_overflow_available())))
        return mbm_overflow_register_row(id,row.text,row.category,error);
    if (mbm.record_count >= MBM_MAX_RECORDS) { *error = "binding registry is full"; return 0; }
    uint32_t imported[16][5];
    int migrate = slot == 0 && mbm_extended_known(id) && !MbmReserved(id) && mbm_legacy_mapping(id, imported)>0;
    if (slot == 0 && mbm_extended_known(id) && !MbmReserved(id) && !migrate) {
        *error = "binding already uses the extended backend";
        return 0;
    }
    const char *reason = "no native action is available";
    uint32_t code = migrate ? MbmAssignAction(id, &reason) : MbmChooseAction(id, slot, &reason);
    if (code == MBM_REFUSED_CODE || code == MBM_EXTENDED_CODE) {
        if (overflow_allowed && mbm_overflow_available() && reason &&
            (!strcmp(reason,MBM_REASON_FULL) || !strcmp(reason,MBM_REASON_RESERVED)))
            return mbm_overflow_register_row(id,row.text,row.category,error);
        *error = reason ? reason : "no native action is available";
        return 0;
    }
    row.session_external = (uint8_t)session_external;
    row.external_owner = owner;
    row.external_generation = owner ? owner->generation : 0;
    row.requested = slot;
    row.swept_count = UINT32_MAX;
    row.epoch = -1;
    row.frame = MBM_NO_FRAME;
    MbmRecord *r = &mbm.records[mbm.record_count++];
    *r = row;
    MbmAddNative(r, code);
    ++mbm.revision;
    *error = NULL;
    return 1;
}

int vpm_mbm_register_owned_native(VpmComponent *owner, const char *id,
    const char *label, const char *category, uint32_t slot, const char **error)
{
    return RegisterNative(owner, 0, id, label, 0, category, slot, 1, error);
}

typedef struct {
    const char *id;
    const vpm_mbm_spec *spec;
    const char **error;
    int result;
} ExternalRegister;
static void RegisterExternal(void *arg)
{
    ExternalRegister *r = arg;
    r->result = RegisterNative(NULL, 1, r->id, r->spec->label, r->spec->label_id, r->spec->category,
                               r->spec->slot, r->spec->backend, r->error);
}
static int32_t ExternalRegisterApi(const char *id, const vpm_mbm_spec *spec, const char **error)
{
    const char *local;
    if (!error) error = &local;
    *error = "invalid native binding registration";
    if (!id || !spec || spec->backend > 2 || (spec->backend == 2 && spec->slot)) return 0;
    if (!spec->label && !spec->label_id) { *error = "a text label or localization ID is required"; return 0; }
    if (!vpm_running(mbm.self)) { *error = "Mod Bindings Menu is not running"; return 0; }
    ExternalRegister arg = {id, spec, error, 0};
    if (!vpm_core_guarded(mbm.self, VPM_CALL_ATTACH, 0, RegisterExternal, &arg)) {
        *error = "Mod Bindings Menu stopped";
        return 0;
    }
    return arg.result;
}
static MbmRecord *ExternalFind(const char *id)
{
    if (!id || !vpm_running(mbm.self)) return NULL;
    for (int i = 0; i < mbm.record_count; ++i) {
        MbmRecord *r = &mbm.records[i];
        if (r->session_external && strcmp(r->id, id) == 0) return r;
    }
    return NULL;
}
typedef struct { MbmRecord *record; int value; } ExternalSample;
static void SampleExternal(void *arg)
{
    ExternalSample *s = arg;
    s->value = mbm_native_down(s->record);
}
static int32_t ExternalDown(const char *id)
{
    MbmRecord *r = ExternalFind(id);
    if (!mbm.ready) return -1;
    if (!r) return mbm_overflow_down(id);
    ExternalSample arg = {r, -1};
    return vpm_core_guarded(mbm.self, VPM_CALL_BINDING, 0, SampleExternal, &arg)
         ? arg.value : -1;
}
static int32_t ExternalInfo(const char *id, vpm_mbm_info *out)
{
    MbmRecord *r = ExternalFind(id);
    if (out) *out = (vpm_mbm_info){0};
    if (!r) {
        if (!vpm_running(mbm.self) || !mbm_overflow_known(id)) return 0;
        if (out) out->backend = 1; /* owned keyboard overflow, never a native action */
        return 1;
    }
    if (out) out->slot = r->slot;
    return 1;
}
static uint32_t ExternalRevision(void) { return mbm.revision; }
static int32_t ExternalReady(void) { return vpm_running(mbm.self) && mbm.ready; }
MBM_EXPORT const vpm_mbm_table *vpm_mbm_api(uint32_t version)
{
    static const vpm_mbm_table api = {1, sizeof(vpm_mbm_table), MBM_ACTIONS, 0,
        ExternalRegisterApi, ExternalDown, ExternalInfo, ExternalRevision, ExternalReady};
    return version == 1 ? &api : NULL;
}

MBM_EXPORT uint32_t vpm_mbm_total_capacity(void)
{
    return MBM_ACTIONS + (mbm_overflow_available() ? MBM_OVERFLOW_LIMIT : 0);
}
