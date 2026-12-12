/* Owned, local keyboard overflow. No extra mods' handlers, native actions,
 * engine input maps or game menu integrations are created or changed. */
#include "mbm_overflow.h"
#include <windows.h>
#include <stdio.h>
#include <string.h>

#define SECTION "mod_bindings_menu.overflow"
#define VIEW_ROWS 9
#define OPEN_KEY VK_F4
#define OPEN_SECTION "mod_bindings_menu.overflow_screen"
#define OPEN_SETTING "open_key"
#define CAPTURE_ROW 1
#define CAPTURE_OPENER 2

static SRWLOCK lock = SRWLOCK_INIT;
static MbmOverflowRegistry registry;
static struct {
    size_t selection, first, capture_row;
    int active, open, capture, screen;
    int opener_conflict;
    uint32_t pending_key;
    uint32_t open_key, next_open_key;
    char pending_id[MBM_OVERFLOW_ID];
    const char *note;
} state;
static volatile LONG has_pending;

static const VpmUser32 *keyboard_api(void)
{
    const VpmUser32 *api=vpm_user32();
    return api && api->GetAsyncKeyState && api->GetForegroundWindow && api->GetWindowThreadProcessId ? api : NULL;
}
static int host_has_screen(const HfApi *api)
{
    return api && api->size >= offsetof(HfApi,screen_show)+sizeof api->screen_show &&
        api->add_screen && api->screen_show;
}
static int can_open(void *user)
{
    (void)user;
    AcquireSRWLockShared(&lock);
    int allowed=state.active && registry.count>0;
    ReleaseSRWLockShared(&lock);
    return allowed;
}
static void opened(void *user, int open)
{
    (void)user;
    AcquireSRWLockExclusive(&lock);
    state.open=open;
    state.capture=0;
    state.note=NULL;
    ReleaseSRWLockExclusive(&lock);
}

static const char *key_name(uint32_t key, int configured, char text[24])
{
    if (!key) return configured ? "Unbound" : "No key set";
    if ((key>='A' && key<='Z') || (key>='0' && key<='9')) {
        text[0]=(char)key; text[1]=0; return text;
    }
    if (key >= VK_F1 && key <= VK_F24) {
        snprintf(text,24,"F%u",(unsigned)(key-VK_F1+1)); return text;
    }
    switch (key) {
        case VK_SPACE: return "Space";
        case VK_TAB: return "Tab";
        case VK_RETURN: return "Enter";
        case VK_DELETE: return "Delete";
        case VK_INSERT: return "Insert";
        case VK_LEFT: return "Left";
        case VK_RIGHT: return "Right";
        case VK_UP: return "Up";
        case VK_DOWN: return "Down";
        case VK_PRIOR: return "Page Up";
        case VK_NEXT: return "Page Down";
        case VK_HOME: return "Home";
        case VK_END: return "End";
        case VK_BACK: return "Backspace";
        default: snprintf(text,24,"Key %u",(unsigned)key); return text;
    }
}
static uint32_t configured_open_key(void)
{
    const char *saved=vpm_setting(OPEN_SECTION,OPEN_SETTING);
    uint32_t key;
    if (saved && !strcmp(saved,"vk:115")) return OPEN_KEY; /* the row registry reserves F4 */
    if (mbm_overflow_parse_key(saved,&key) && key>=VK_F1 && key<=VK_F24) return key;
    return OPEN_KEY;
}

static int row_uses_key(uint32_t key)
{
    for (size_t i=0; i<registry.count; ++i) if (registry.rows[i].key==key) return 1;
    return 0;
}

static void queue_opener(uint32_t key)
{
    if (InterlockedCompareExchange(&has_pending,0,0)) return;
    state.pending_id[0]=0; /* the dedicated opener setting, not a row */
    state.pending_key=key;
    InterlockedExchange(&has_pending,1);
    state.note="Saving...";
}

static void clamp_selection(void)
{
    size_t max=registry.count ? registry.count-1 : 0;
    if (state.selection>max) state.selection=max;
    if (state.selection<state.first) state.first=state.selection;
    if (state.first+VIEW_ROWS<=state.selection) state.first=state.selection-VIEW_ROWS+1;
}
static void move_selection(int delta)
{
    if (delta<0 && state.selection<(size_t)-delta) state.selection=0;
    else state.selection=(size_t)((int)state.selection+delta);
    clamp_selection();
}
static void queue_change(size_t index, uint32_t key)
{
    if (index>=registry.count || InterlockedCompareExchange(&has_pending,0,0)) return;
    strcpy(state.pending_id,registry.rows[index].id);
    state.pending_key=key;
    InterlockedExchange(&has_pending,1);
    state.note="Saving…";
}
static int draw_screen(void *user,const HfDraw *g,const HfInput *in,float dt)
{
    (void)user; (void)dt;
    if (in->closing) return 0;
    MbmOverflowRow visible[VIEW_ROWS];
    size_t first, selection, total, n=0;
    int waiting, opener_conflict;
    uint32_t opener, next_opener;
    const char *note;
    AcquireSRWLockExclusive(&lock);
    if (!state.active) { ReleaseSRWLockExclusive(&lock); return 0; }
    clamp_selection();
    int is_capturing=state.capture, began_capture=0;
    for (uint32_t i=0; i<in->key_count && i<16; ++i) {
        uint32_t key=in->keys[i];
        if (is_capturing==CAPTURE_OPENER) {
            if (key<VK_F1 || key>VK_F24) state.note="Choose a function key (F1 to F24).";
            else if (row_uses_key(key)) state.note="That key is already assigned to an overflow binding.";
            else { queue_opener(key); state.capture=0; break; }
        } else if (is_capturing==CAPTURE_ROW) {
            if (key==state.open_key || key==state.next_open_key)
                state.note="That key opens this panel.";
            else if (mbm_overflow_can_bind(key)) {
                queue_change(state.capture_row,key); state.capture=0; break;
            } else state.note="That key isn't supported. Try another.";
        } else if (began_capture) break;
        else if (key==VK_UP) move_selection(-1);
        else if (key==VK_DOWN) move_selection(1);
        else if (key==VK_PRIOR) move_selection(-VIEW_ROWS);
        else if (key==VK_NEXT) move_selection(VIEW_ROWS);
        else if (key==VK_HOME) move_selection(-MBM_OVERFLOW_LIMIT);
        else if (key==VK_END) move_selection(MBM_OVERFLOW_LIMIT);
        else if (key==VK_DELETE && registry.count) queue_change(state.selection,0);
        else if (key==VK_BACK && !InterlockedCompareExchange(&has_pending,0,0)) {
            state.capture=CAPTURE_OPENER; state.note=NULL; began_capture=1;
        } else if (key==VK_RETURN && registry.count && !InterlockedCompareExchange(&has_pending,0,0)) {
            state.capture=CAPTURE_ROW; state.capture_row=state.selection; state.note=NULL; began_capture=1;
        }
    }
    if (!state.capture && in->wheel) move_selection(in->wheel>0?-3:3);
    first=state.first; selection=state.selection; total=registry.count; note=state.note; waiting=state.capture;
    opener=state.open_key; next_opener=state.next_open_key; opener_conflict=state.opener_conflict;
    while (n<VIEW_ROWS && first+n<total) { visible[n]=registry.rows[first+n]; ++n; }
    ReleaseSRWLockExclusive(&lock);

    const HfColour bg=HF_RGBA(15,19,25,250), line=HF_RGBA(53,68,85,255),
        yellow=HF_RGBA(255,230,55,255), white=HF_RGBA(236,240,244,255), muted=HF_RGBA(167,182,195,255);
    /* Use the host's own coordinate range and cap the panel for the common 720p+ viewport. */
    float x=52, y=42, right=721, bottom=y+122+VIEW_ROWS*36;
    if (g->backdrop) g->backdrop(.22f,0,0);
    g->rect(x,y,right,bottom,bg,line,1);
    g->text(x+19,y+24,"MOD BINDINGS · OVERFLOW",24,HF_FACE_TITLE,HF_ALIGN_LEFT,yellow);
    char open_text[96], current_key[24], next_key[24];
    const char *current=key_name(opener,1,current_key), *next=key_name(next_opener,1,next_key);
    if (opener_conflict)
        snprintf(open_text,sizeof open_text,"Open: %s (saved key %s was busy).",current,next);
    else if (next_opener && next_opener!=opener)
        snprintf(open_text,sizeof open_text,"Open: %s (next session: %s). Native Controls unchanged.",current,next);
    else
        snprintf(open_text,sizeof open_text,"Open: %s. Keyboard only. Native Controls unchanged.",current);
    g->text(x+19,y+52,open_text,15,HF_FACE_BODY,HF_ALIGN_LEFT,muted);
    char counter[80];
    snprintf(counter,sizeof counter,"%u of %u overflow bindings",(unsigned)(total?selection+1:0),(unsigned)total);
    g->text(right-17,y+49,counter,14,HF_FACE_BODY,HF_ALIGN_RIGHT,muted);
    for (size_t i=0;i<n;++i) {
        const MbmOverflowRow *r=&visible[i];
        float at=y+82+i*36;
        if (first+i==selection) g->rect(x+12,at-15,right-12,at+16,HF_RGBA(43,51,62,255),yellow,1);
        g->clip_push(x+20,at-15,right-149,at+16);
        g->text(x+20,at,r->label,17,HF_FACE_BODY,HF_ALIGN_LEFT,white);
        g->clip_pop();
        char key[24];
        g->text(right-21,at,key_name(r->key,r->configured,key),16,HF_FACE_BODY,HF_ALIGN_RIGHT,yellow);
    }
    const char *footer=note ? note : waiting==CAPTURE_OPENER ?
        "Press F1 to F24. The new opener takes effect next session." :
        waiting==CAPTURE_ROW ? "Press a new key. Esc closes without saving." :
        "Up / Down Select | Enter Rebind | Delete Unbind | Backspace Change open key | Esc Close";
    g->text(x+19,bottom-19,footer,15,HF_FACE_BODY,HF_ALIGN_LEFT,waiting?yellow:muted);
    return 1;
}

int mbm_overflow_available(void)
{
    AcquireSRWLockShared(&lock);
    int ready=state.active;
    ReleaseSRWLockShared(&lock);
    return ready;
}
void mbm_overflow_start(VpmComponent *self)
{
    const HfApi *api=vpm_hf();
    if (!host_has_screen(api) || !keyboard_api()) {
        vpm_log(self,"Overflow keyboard bindings unavailable; keeping 36 native mod actions.");
        return;
    }
    uint32_t wanted=configured_open_key();
    if (!state.screen) {
        HfScreen screen={sizeof screen,"Megapack overflow bindings",wanted,HF_SCREEN_MODAL,NULL,draw_screen,opened,can_open};
        state.screen=api->add_screen(vpm_mod(),&screen);
        if (!state.screen && wanted!=OPEN_KEY) {
            char key[24];
            vpm_log(self,"Overflow opener %s refused; trying F4 without changing saved settings.",key_name(wanted,1,key));
            screen.key=OPEN_KEY;
            state.screen=api->add_screen(vpm_mod(),&screen);
        }
        if (state.screen) state.open_key=screen.key;
    }
    if (!state.screen) {
        vpm_log(self,"Overflow screen registration refused; keeping 36 native actions.");
        return;
    }
    AcquireSRWLockExclusive(&lock);
    state.next_open_key=wanted;
    state.opener_conflict=state.open_key!=wanted;
    state.active=1;
    ReleaseSRWLockExclusive(&lock);
    char key[24];
    vpm_log(self,"Overflow bindings available: %s, keyboard only. Native mod actions unchanged.",key_name(state.open_key,1,key));
}
void mbm_overflow_stop(void)
{
    AcquireSRWLockExclusive(&lock);
    state.active=state.open=state.capture=0;
    state.selection=state.first=0;
    registry.count=0;
    state.note=NULL;
    InterlockedExchange(&has_pending,0);
    int screen=state.screen;
    ReleaseSRWLockExclusive(&lock);
    if (screen && host_has_screen(vpm_hf())) vpm_hf()->screen_show(vpm_mod(),screen,0);
}

int mbm_overflow_register_row(const char *id,const char *label,const char *category,const char **error)
{
    if (!mbm_overflow_available()) { *error="overflow bindings are unavailable"; return 0; }
    const char *saved=vpm_setting(SECTION,id);
    uint32_t key=0;
    int configured=mbm_overflow_parse_key(saved,&key);
    AcquireSRWLockExclusive(&lock);
    /* A settings edit outside the panel may pick a key already used by a row. Keep its file value, but do not
     * fire both the row's action and the panel from the same key. */
    if (key==state.open_key || key==state.next_open_key) { key=0; configured=0; }
    int result=mbm_overflow_add(&registry,id,label,category,key);
    if (result==MBM_OVERFLOW_ADDED && configured) (void)mbm_overflow_rebind(&registry,id,key);
    ReleaseSRWLockExclusive(&lock);
    if (result>0) {
        if (result==MBM_OVERFLOW_ADDED) ++mbm.revision;
        *error=NULL;
        return 1;
    }
    *error=result==MBM_OVERFLOW_FULL ? "all 352 overflow bindings in use" :
        result==MBM_OVERFLOW_CONFLICT ? "binding id is already registered differently" : "invalid overflow binding";
    return 0;
}
int mbm_overflow_known(const char *id)
{
    AcquireSRWLockShared(&lock);
    int known=mbm_overflow_lookup(&registry,id)!=NULL;
    ReleaseSRWLockShared(&lock);
    return known;
}
static int read_key(uint32_t key,void *user)
{
    const VpmUser32 *api=user;
    return (api->GetAsyncKeyState((int)key) & 0x8000)!=0;
}
int mbm_overflow_down(const char *id)
{
    AcquireSRWLockShared(&lock);
    const MbmOverflowRow *row=mbm_overflow_lookup(&registry,id);
    uint32_t key=row?row->key:0;
    int known=row!=NULL, open=state.open, active=state.active;
    ReleaseSRWLockShared(&lock);
    if (!active || !known) return -1;
    if (open || !key) return 0;
    const VpmUser32 *api=keyboard_api();
    unsigned long pid=0;
    void *window=api?api->GetForegroundWindow():NULL;
    if (!window || !api->GetWindowThreadProcessId(window,&pid) || pid!=GetCurrentProcessId()) return 0;
    /* Query only the explicitly configured key and only for this process's foreground window. */
    return read_key(key,(void*)api);
}
void mbm_overflow_flush_ui(void)
{
    if (!InterlockedCompareExchange(&has_pending,0,0)) return;
    char id[MBM_OVERFLOW_ID], value[16];
    uint32_t key;
    AcquireSRWLockExclusive(&lock);
    strcpy(id,state.pending_id);
    key=state.pending_key;
    InterlockedExchange(&has_pending,0);
    ReleaseSRWLockExclusive(&lock);
    if (id[0]==0) {
        snprintf(value,sizeof value,"vk:%u",(unsigned)key);
        vpm_setting_put(OPEN_SECTION,OPEN_SETTING,value);
        const char *stored=vpm_setting(OPEN_SECTION,OPEN_SETTING);
        int kept=stored && !strcmp(stored,value);
        int saved=kept && vpm_settings_save_confirmed();
        AcquireSRWLockExclusive(&lock);
        if (saved) {
            state.next_open_key=key;
            state.opener_conflict=0;
        }
        state.note=saved ? "Open key saved. It takes effect next session." :
            "Open key not written. Current key stays active.";
        ReleaseSRWLockExclusive(&lock);
        return;
    }
    if (!mbm_overflow_format_key(key,value,sizeof value) || !mbm_overflow_known(id)) return;
    vpm_setting_put(SECTION,id,value);
    const char *stored=vpm_setting(SECTION,id);
    int kept=stored && !strcmp(stored,value);
    int saved=kept && vpm_settings_save_confirmed();
    AcquireSRWLockExclusive(&lock);
    if (kept) {
        (void)mbm_overflow_rebind(&registry,id,key);
        state.note=!saved?"Updated for this session; settings could not be written":
            key?"Binding updated":"Binding cleared";
        ++mbm.revision;
    } else state.note="Could not store the binding; previous key kept";
    ReleaseSRWLockExclusive(&lock);
}
