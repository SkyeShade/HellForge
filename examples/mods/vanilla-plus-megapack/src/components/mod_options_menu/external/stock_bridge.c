#include "../mom.h"
#include "../external_rows.h"
#include "../../../core/vpm_core.h"
#include "../../../core/legacy_menu_parse.h"
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#define MomCategory ExternalMomCategory
#include "mom_registry.h"
#undef MomCategory

static int live;

static unsigned char cancelled[MOM_OPTIONS];
static int unloading(void){return !live;}
static int ready(void){return live && mom.external_ready && vpm_running(mom.self);}
static void clear_pending(unsigned i)
{
    if(i>=MOM_OPTIONS)return;
    const unsigned key=MOM_EXTERNAL_FIRST+i;
    if(mom.pendingSet[key]){
        mom.pendingSet[key]=0;
        mom.pending[key]=0;
        mom.pendingCount--;
    }
    cancelled[i]=1; /* redraw also when set() repeats the existing value */
}
typedef struct {MomChanged fn;const char *key;double value;void *context;} Change;
static void change_call(void *arg)
{
    Change *c=arg;
    c->fn(c->key,c->value,c->context);
}
static void change(MomChanged fn,const char *key,double value,void *context)
{
    if(!ready())return;
    Change c={fn,key,value,context};
    (void)vpm_core_guarded(mom.self,VPM_CALL_OPTION,0,change_call,&c);
}
/* Standalone Mod Options values are saved as key<TAB>value. Read once
 * from the redirected Local AppData; never touch or rewrite the old files. */
static struct {char key[97], value[32];} legacy_options[512];
static size_t legacy_options_count;
static int legacy_options_loaded;
static void read_options_file(const wchar_t *name)
{
    wchar_t root[MAX_PATH], path[MAX_PATH];
    DWORD n=GetEnvironmentVariableW(L"LOCALAPPDATA",root,MAX_PATH);
    if(!n || n>=MAX_PATH) return;
    int chars=swprintf(path,MAX_PATH,L"%ls\\CowboyBingus\\Helldivers2\\Logs\\%ls",root,name);
    if(chars<0 || chars>=MAX_PATH) return;
    FILE *fp=_wfopen(path,L"rb");
    if(!fp) return;
    char line[256];
    while(legacy_options_count<sizeof legacy_options/sizeof legacy_options[0] && fgets(line,sizeof line,fp)){
        size_t len=strlen(line);
        if(len==sizeof line-1 && line[len-1]!='\n'){
            int c; do{c=fgetc(fp);}while(c!=EOF && c!='\n');
            continue;
        }
        const char *key,*value;
        if(!vpm_legacy_option_line(line,&key,&value)) continue;
        size_t i=0;
        while(i<legacy_options_count && strcmp(legacy_options[i].key,key)) ++i;
        if(i!=legacy_options_count) continue;
        strcpy(legacy_options[i].key,key);
        strcpy(legacy_options[i].value,value);
        ++legacy_options_count;
    }
    fclose(fp);
}
static const char *legacy_options_lookup(const char *key)
{
    if(!legacy_options_loaded){
        legacy_options_loaded=1;
        read_options_file(L"ModOptionsMenu.values");
        read_options_file(L"ModOptionsMenu.values.bak");
        if(legacy_options_count)
            vpm_log(mom.self,"Read %u legacy standalone Options values (current pack settings take precedence).",(unsigned)legacy_options_count);
    }
    for(size_t i=0;i<legacy_options_count;++i)
        if(!strcmp(legacy_options[i].key,key)) return legacy_options[i].value;
    return NULL;
}
static void log_lua_registration(const char *key,const char *refusal)
{
    if (refusal) vpm_log(mom.self,"Lua option %s refused: %s.",key,refusal);
    else vpm_log(mom.self,"Registered Lua option %s.",key);
}
static void log_lua_ready(int registry_ready,int view_ready)
{
    vpm_log(mom.self,"Lua Options registry %s (native view %s).",
            registry_ready?"ready":"unavailable",view_ready?"ready":"not ready");
}
static const MomHost host={.unloading=unloading,.ready=ready,.lookup=vpm_setting,.legacy_lookup=legacy_options_lookup,
    .store=vpm_setting_put,.flush=vpm_settings_save_now,.clear_pending=clear_pending,
    .native_change=change,.log_lua_registration=log_lua_registration,.log_lua_ready=log_lua_ready};
void mom_external_start(void)
{
    mom_reset();
    legacy_options_loaded=0; legacy_options_count=0;
    memset(cancelled,0,sizeof cancelled);
    mom_attach(&host);
    live=1;
}
void mom_external_stop(void)
{
    live=0;
    mom.external_ready=0;
    mom_reset();
}
int mom_external_count(void){return live?mom_row_count():0;}
int mom_external_categories(void){return live?mom_category_count():0;}
const char *mom_external_title(int i)
{
    const ExternalMomCategory *c=live?mom_category(i):NULL;
    return c?c->label:NULL;
}
int mom_external_read(int i,MomExternalRow *out)
{
    const MomRow *r=live?mom_row(i+1):NULL;
    if(!r || !out)return 0;
    *out=(MomExternalRow){.kind=(unsigned)r->kind,.category=(unsigned)r->category,
        .choice_count=r->choice_count,.decimals=r->decimals,.gap=r->gap,
        .label=r->label,.description=r->description,.min=r->min,.max=r->max,
        .step=r->step,.value=r->value};
    memcpy(out->choices,r->choice,sizeof out->choices);
    return 1;
}
int mom_external_apply(int i,double value){return live && mom_ui_change(i+1,value);}
uint32_t mom_external_revision(void){return mom_generation();}
int mom_external_take_cancel(int i)
{
    if(i<0 || i>=MOM_OPTIONS)return 0;
    const int had=cancelled[i];cancelled[i]=0;return had;
}
