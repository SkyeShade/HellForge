#include "mom_registry.h"
#include "mom_poll_bridge.h"
#include "mom_text.h"
#include <float.h>
#include <math.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#ifdef _WIN32
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#endif
#ifdef _MSC_VER
#include <intrin.h>
#define CALLER() _ReturnAddress()
#elif defined(__GNUC__) || defined(__clang__)
#define CALLER() __builtin_extract_return_addr(__builtin_return_address(0))
#else
#define CALLER() NULL
#endif
_Static_assert(sizeof(MomApi)==56 && offsetof(MomApi,register_option)==16,"x64 MOM ABI");
_Static_assert(sizeof(MomOption)==112 && offsetof(MomOption,has_default)==52 && offsetof(MomOption,min)==80,"v1 descriptor");
_Static_assert(sizeof(MomRegistration)==336 && offsetof(MomRegistration,choice_count)==192 && offsetof(MomRegistration,label_ref)==260,"registration snapshot");
_Static_assert(sizeof(MomRow)==376 && offsetof(MomRow,value)==360 && offsetof(MomRow,gap)==348,"UI row");
_Static_assert(sizeof(MomCategory)==208 && offsetof(MomCategory,label)==200,"category");
typedef struct {char key[97];uint32_t ref;MomChanged fn;void *context;} Listener;
_Static_assert(sizeof(Listener)==120,"listener");
static const char section[]="mod_options_menu.values";
static MomHost host;
static MomRow rows[MOM_OPTIONS];static MomCategory groups[MOM_CATEGORIES];
static MomRegistration saved[MOM_OPTIONS];static Listener listeners[MOM_LISTENERS];
static int row_count,group_count,saved_count,listener_count;
static unsigned char lua_owned[MOM_OPTIONS];
static uint32_t generation;
enum { POLL_CAP=128 };
typedef struct { char key[97]; double value; } PollEvent;
static PollEvent poll_events[POLL_CAP];
static char poll_keys[MOM_OPTIONS][97];
static unsigned poll_head,poll_count,poll_watches;
static int poll_overrun;
static uint32_t poll_epoch=1;
static int poll_ready_logged=-1;

void mom_attach(const MomHost *hooks){
    host=hooks?*hooks:(MomHost){0};
    mom_text_intern_with(host.intern);
}
const MomRow *mom_row(int idx){return idx>0&&idx<=row_count?&rows[idx-1]:NULL;}
const MomCategory *mom_category(int idx){return idx>=0&&idx<group_count?&groups[idx]:NULL;}
int mom_row_count(void){return row_count;}
int mom_category_count(void){return group_count;}
uint32_t mom_generation(void){return generation;}
static MomRow *find(const char *key){
    if(key)for(int i=0;i<row_count;i++)if(!strcmp(key,rows[i].key))return rows+i;
    return NULL;
}
int mom_kind(const char *key){const MomRow *r=find(key);return r?r->kind:0;}
static int alnum_byte(unsigned c){return (c>='0'&&c<='9')||(c>='A'&&c<='Z')||(c>='a'&&c<='z');}
static int valid_key(const char *s){
    if(!s||!*s||strlen(s)>96)return 0;
    for(;*s;s++)if((unsigned char)*s<32||*s==127)return 0;
    return 1;
}
static int valid_mod_id(const char *s){
    if(!*s||strlen(s)>64)return 0;
    for(;*s;s++)if(!alnum_byte((unsigned char)*s)&&!strchr("_.-/:",*s))return 0;
    return 1;
}
static int valid_number(const MomRow *r,double v){
    if(r->kind==1)return v==0||v==1;
    if(r->kind==2)return v>=1&&v<=r->choice_count&&floor(v)==v;
    return v>=r->min&&v<=r->max;
}
static int snap(const MomRow *r,double in,double *out){
    if(!isfinite(in))return 0;
    double nearest=r->min+r->step*floor((in-r->min)/r->step+.5);
    char s[64];snprintf(s,sizeof s,"%.*f",r->decimals,fmin(r->max,fmax(r->min,nearest)));
    *out=strtod(s,NULL);return 1;
}
int mom_parse_value(const MomRow *r,const char *s,double *out){
    if(!r||!s||!out)return 0;
    if(r->kind==1){if(!strcmp(s,"true")){*out=1;return 1;}if(!strcmp(s,"false")){*out=0;return 1;}return 0;}
    char *end;double v=strtod(s,&end);if(end==s||*end)return 0;
    if(r->kind==3&&!snap(r,v,&v))return 0;
    if(!valid_number(r,v))return 0;
    *out=v;return 1;
}
static const char *derived_name(const char *path){
    if(!path||!strstr(path,"mods/"))return NULL;
    const char *s=strrchr(strstr(path,"mods/"),'/')+1;char buf[64];size_t n=0;
    while(n<63&&(alnum_byte((unsigned char)s[n])||s[n]=='_')){buf[n]=s[n]=='_'?' ':s[n];n++;}
    buf[n]=0;return mom_text(buf,40);
}
static int same(const MomRow *r,const MomRow *n){
    if(r->kind!=n->kind||r->default_value!=n->default_value||r->label!=n->label||r->description!=n->description)return 0;
    if(r->kind==3)return r->min==n->min&&r->max==n->max&&r->step==n->step;
    if(r->kind==2){
        if(r->choice_count!=n->choice_count)return 0;
        for(int i=0;i<r->choice_count;i++)if(r->choice[i]!=n->choice[i])return 0;
    }
    return 1;
}
static int rejected(const char **error,const char *message){*error=message;return -1;}
/* Returns -1 refused, 0 identical declaration, 1 newly allocated. */
static int add(const MomRegistration *d,const char **err){
    if(!d||!valid_key(d->key))return rejected(err,"invalid option registration");
    const char *name=NULL;
    if(d->mod && !(name=mom_text(d->mod,40)))return rejected(err,"invalid mod name");
    if(d->mod_id&&!valid_mod_id(d->mod_id))return rejected(err,"invalid mod_id");
    MomRow r={0};snprintf(r.key,sizeof r.key,"%s",d->key);
    if(!(r.label=mom_text(d->label,64)))return rejected(err,"invalid option registration");
    r.gap=d->gap;
    if(d->description && !(r.description=mom_text(d->description,400)))return rejected(err,"invalid description");
    const char *type=d->type?d->type:"";
    if(!strcmp(type,"toggle")){
        r.kind=1;r.choice_count=2;r.choice_text_id[0]=0xa090be2e;r.choice_text_id[1]=0x13dc1da2;
        r.default_value=d->has_default?d->toggle_default:0;
    }else if(!strcmp(type,"choice")){
        r.kind=2;r.choice_count=d->choice_count;
        if(r.choice_count<2||r.choice_count>16)return rejected(err,"choices must list 2 to 16 names");
        for(int i=0;i<r.choice_count;i++){
            const char *s=mom_text(d->choices[i],48);if(!s)return rejected(err,"invalid choice name");
            r.choice[i]=mom_upper(s);r.choice_text_id[i]=mom_choice_id(r.choice[i]);
        }
        r.default_value=d->has_default?d->default_value:1;
    }else if(!strcmp(type,"slider")){
        r.kind=3;r.min=d->min;r.max=d->max;r.step=d->has_step?d->step:1;
        double span=r.max-r.min;
        if(!d->has_min||!d->has_max||!(r.max>r.min&&r.step>0&&r.step<=span))
            return rejected(err,"slider needs min < max and 0 < step <= max - min");
        if(r.min < -FLT_MAX||r.max>FLT_MAX||span>FLT_MAX||r.step<FLT_MIN)
            return rejected(err,"slider min, max and step must be finite floats");
        double t=r.step;while(r.decimals<3&&fabs(t-floor(t+.5))>1e-6){t*=10;++r.decimals;}
        if(!r.decimals&&fmod(r.min,1)!=0)r.decimals=1;
        r.default_value=r.min;
        if(d->has_default&&!snap(&r,d->default_value,&r.default_value))return rejected(err,"invalid default");
    }else return rejected(err,"type must be toggle, choice or slider");
    if(!valid_number(&r,r.default_value))return rejected(err,"invalid default");
    MomRow *old=find(r.key);
    if(old){if(!same(old,&r))return rejected(err,"option already registered differently");*err=NULL;return 0;}
    if(row_count>=MOM_OPTIONS)return rejected(err,"too many options");
    if(!name)name=derived_name(d->source);
    name=mom_upper(name?name:"UNNAMED MOD");
    const char *source=d->mod_id?"":(d->source?d->source:"");int cat;
    for(cat=0;cat<group_count;cat++){
        const MomCategory *g=groups+cat;
        if(d->mod_id?!strcmp(g->mod_id,d->mod_id):(!*g->mod_id&&!strcmp(g->source,source)&&!strcmp(g->label,name)))break;
    }
    if(cat==group_count){
        if(cat>=MOM_CATEGORIES)return rejected(err,"all mod categories are in use");
        MomCategory *g=groups+group_count++;
        snprintf(g->mod_id,sizeof g->mod_id,"%s",d->mod_id?d->mod_id:"");
        snprintf(g->source,sizeof g->source,"%s",source);g->label=name;
    }
    int count=0;for(int i=0;i<row_count;i++)if(rows[i].category==cat)count++;
    if(count>=64)return rejected(err,"mod already has 64 options");
    r.category=cat;r.value=r.default_value;
    if(!mom_parse_value(&r,host.lookup?host.lookup(section,r.key):NULL,&r.value) && host.legacy_lookup)
        mom_parse_value(&r,host.legacy_lookup(r.key),&r.value);
    rows[row_count++]=r;++generation;*err=NULL;return 1;
}
static char *dupstr(const char *s){if(!s)return NULL;size_t n=strlen(s)+1;char *p=malloc(n);if(p)memcpy(p,s,n);return p;}
int mom_register(const MomRegistration *d,const char **err){
    const char *unused;int status=add(d,err?err:&unused);
    if(status==1&&saved_count<MOM_OPTIONS){
        MomRegistration *a=saved+saved_count++;*a=*d;
        a->key=dupstr(d->key);a->type=dupstr(d->type);a->label=dupstr(d->label);
        a->mod=dupstr(d->mod);a->mod_id=dupstr(d->mod_id);a->source=dupstr(d->source);
        a->description=dupstr(d->description);
        for(int i=0;i<d->choice_count&&i<16;i++)a->choices[i]=dupstr(d->choices[i]);
    }
    return status>=0;
}
static void clear_active(void){
    memset(rows,0,sizeof rows);memset(groups,0,sizeof groups);row_count=group_count=0;
}
void mom_rebuild(void){
    clear_active();for(int i=0;i<saved_count;i++){const char *error;
        if(add(saved+i,&error)<0&&host.log_omission)host.log_omission(saved[i].key,error);
    }++generation;
}
static int refresh(const char **p,uint32_t ref,const char *(*lookup)(uint32_t)){
    if(ref){const char *s=lookup(ref);if(s){free((void*)*p);*p=dupstr(s);return 1;}}return 0;
}
int mom_relocalize(const char *(*lookup)(uint32_t)){
    int changed=0;if(!lookup)return 0;
    for(int i=0;i<saved_count;i++){MomRegistration *d=saved+i;
        changed|=refresh(&d->label,d->label_ref,lookup);
        changed|=refresh(&d->description,d->description_ref,lookup);
        changed|=refresh(&d->mod,d->mod_ref,lookup);
        for(int j=0;j<d->choice_count&&j<16;j++)changed|=refresh(&d->choices[j],d->choice_ref[j],lookup);
    }if(changed)mom_rebuild();return changed;
}
void mom_reset(void){
    poll_head=poll_count=poll_watches=0;poll_overrun=0;poll_ready_logged=-1;
    if (++poll_epoch==0) ++poll_epoch;
    clear_active();for(int i=0;i<saved_count;i++){MomRegistration *d=saved+i;
        free((void*)d->key);free((void*)d->type);free((void*)d->label);free((void*)d->mod);
        free((void*)d->mod_id);free((void*)d->source);free((void*)d->description);
        for(int j=0;j<d->choice_count&&j<16;j++)free((void*)d->choices[j]);
    }saved_count=listener_count=0;generation=0;memset(lua_owned,0,sizeof lua_owned);mom_external_text_reset();
}
static int register_public_source(const char *key,const MomOption *o,const char *provided_source,const void *caller,const char **err){
    if(!key||!o){if(err)*err="invalid option registration";return 0;}
    MomRegistration r={.key=key,.type=o->type,.label=o->label,.mod=o->mod,
        .mod_id=o->mod_id,.description=o->description,.has_default=!!o->has_default,
        .default_value=o->default_value,.toggle_default=o->default_value==0?0:o->default_value==1?1:-1,
        .has_min=!!o->has_min,.has_max=!!o->has_max,.has_step=!!o->has_step,
        .min=o->min,.max=o->max,.step=o->step,.gap=!!o->gap};
    if(o->choices){
        r.choice_count=o->choice_count<0?0:o->choice_count>17?17:o->choice_count;
        for(int i=0;i<r.choice_count&&i<16;i++)r.choices[i]=o->choices[i];
    }
    char source[268];
    if(provided_source) r.source=provided_source;
    else if(!o->mod&&!o->mod_id){
        const char *path=NULL;
#ifdef _WIN32
        char buf[260];HMODULE module;
#endif
        if(host.caller_module)path=host.caller_module(caller);
#ifdef _WIN32
        else if(GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                                    (LPCSTR)caller,&module)&&GetModuleFileNameA(module,buf,sizeof buf)){
            buf[sizeof(buf)-1]=0;path=buf;
        }
#endif
        if(path){const char *last=strrchr(path,'\\');snprintf(source,sizeof source,"mods/%s",last?last+1:path);r.source=source;}
    }
    return mom_register(&r,err);
}
static int register_public(const char *key,const MomOption *o,const char **err){
    return register_public_source(key,o,NULL,CALLER(),err);
}
static int get(const char *key,double *out){MomRow *r=find(key);if(!r)return 0;if(out)*out=r->value;return 1;}
static void store(const MomRow *r){
    if(!host.store)return;
    char buf[32];
    if(r->kind==1)snprintf(buf,sizeof buf,"%s",r->value?"true":"false");
    else if(r->kind==2)snprintf(buf,sizeof buf,"%d",(int)r->value);
    else snprintf(buf,sizeof buf,"%.6g",r->value);
    host.store(section,r->key,buf);
}
static int set(const char *key,double value,const char **err){
    MomRow *r=find(key);if(!r){if(err)*err="unknown option";return 0;}
    if((r->kind==3&&!snap(r,value,&value))||!valid_number(r,value)){if(err)*err="invalid value";return 0;}
    if(host.clear_pending)host.clear_pending((unsigned)(r-rows));
    if(r->value!=value){r->value=value;store(r);if(host.flush)host.flush();}
    ++generation;return 1;
}
static int on_change(const char *key,MomChanged fn,void *context){
    if(!key||!fn||listener_count>=MOM_LISTENERS)return 0;
    Listener *l=listeners+listener_count++;snprintf(l->key,sizeof l->key,"%s",key);
    l->ref=0;l->fn=fn;l->context=context;return 1;
}
/* Keep current rows and native listeners. VM reference numbers belong
 * only to their previous lease and cannot resolve in a replacement VM. */
int mom_set_lua_refs(const MomRegistration *d,int newly_registered)
{
    for(int i=0;i<saved_count;i++){
        MomRegistration *r=&saved[i];
        if(!r->key || strcmp(r->key,d->key))continue;
        if(newly_registered)lua_owned[i]=1;
        if(!lua_owned[i])return 0;
        r->label_ref=d->label_ref;
        r->description_ref=d->description_ref;
        r->mod_ref=d->mod_ref;
        memcpy(r->choice_ref,d->choice_ref,sizeof r->choice_ref);
        return 1;
    }
    return 0;
}
void mom_forget_lua_refs(void)
{
    int kept=0;
    for(int i=0;i<listener_count;i++)
        if(listeners[i].fn)listeners[kept++]=listeners[i];
    listener_count=kept;
    for(int i=0;i<saved_count;i++){
        MomRegistration *r=&saved[i];
        r->label_ref=r->description_ref=r->mod_ref=0;
        memset(r->choice_ref,0,sizeof r->choice_ref);
    }
}
int mom_on_lua_change(const char *key,uint32_t ref){
    if(!key||listener_count>=MOM_LISTENERS)return 0;
    Listener *l=listeners+listener_count++;snprintf(l->key,sizeof l->key,"%s",key);l->ref=ref;l->fn=NULL;l->context=NULL;return 1;
}
int mom_ui_change(int index,double v){
    if(index<1||index>row_count)return 0;
    MomRow *r=rows+index-1;if(!valid_number(r,v))return 0;
    r->value=v;store(r);++generation;
    for(int i=0;i<listener_count;i++){Listener *l=listeners+i;if(strcmp(l->key,r->key))continue;
        if(l->fn){if(host.native_change)host.native_change(l->fn,r->key,r->value,l->context);else l->fn(r->key,r->value,l->context);}
        else if(host.lua_change)host.lua_change(l->ref,r->key,r->kind,r->value);
    }return 1;
}
static int ready(void){return host.ready&&host.ready();}
static const MomApi api={1,56,112,64,register_public,get,set,on_change,ready};
const MomApi *vpm_mom_api(uint32_t version){return version==1&&(!host.unloading||!host.unloading())?&api:NULL;}
static int poll_available(void) { return vpm_mom_api(1)!=NULL && host.ready!=NULL; }

static void poll_change(const char *key,double value,void *unused){
    (void)unused;
    if(poll_count==POLL_CAP){poll_overrun=1;return;}
    PollEvent *e=&poll_events[(poll_head+poll_count)%POLL_CAP];
    snprintf(e->key,sizeof e->key,"%s",key);
    e->value=value;
    ++poll_count;
}
int vpm_mom_poll_register_source(const char *key,const MomOption *spec,const char *source,const char **error){
    const char *why=NULL;
    int result=0, before=row_count;
    if(!poll_available())why="Mod Options Menu is unavailable";
    else if(source && strlen(source)>127)why="source exceeds 127 bytes";
    else {
        /* Empty source intentionally suppresses native return-address attribution. */
        result=register_public_source(key,spec,source?source:"",NULL,&why);
    }
    if(error)*error=why;
    if(host.log_lua_registration && (!result || before!=row_count))
        host.log_lua_registration(valid_key(key)?key:"<invalid key>",result?NULL:why?why:"registration refused");
    return result;
}
int vpm_mom_poll_register(const char *key,const MomOption *spec,const char **error){
    return vpm_mom_poll_register_source(key,spec,NULL,error);
}
int vpm_mom_poll_kind(const char *key){return poll_available()?mom_kind(key):0;}
int vpm_mom_poll_get(const char *key,double *out){
    int kind=vpm_mom_poll_kind(key);
    return kind && get(key,out)?kind:0;
}
int vpm_mom_poll_set(const char *key,double value,const char **error){
    if(error)*error=NULL;
    if(!poll_available()){if(error)*error="Mod Options Menu is unavailable";return 0;}
    return set(key,value,error);
}
int vpm_mom_poll_watch(const char *key){
    if(!vpm_mom_poll_kind(key))return 0;
    for(unsigned i=0;i<poll_watches;++i)if(strcmp(key,poll_keys[i])==0)return 1;
    if(poll_watches==MOM_OPTIONS || !on_change(key,poll_change,NULL))return 0;
    snprintf(poll_keys[poll_watches++],sizeof poll_keys[0],"%s",key);
    return 1;
}
int vpm_mom_poll_next(char *key,uint32_t cap,double *value){
    if(!key || !cap || !value)return -1;
    if(!poll_available())return 0;
    if(poll_overrun){poll_overrun=0;return -2;}
    if(!poll_count)return 0;
    const PollEvent *e=&poll_events[poll_head];
    size_t n=strlen(e->key)+1;
    if(n>cap)return -1;
    memcpy(key,e->key,n);*value=e->value;
    poll_head=(poll_head+1)%POLL_CAP;--poll_count;
    return 1;
}
uint32_t vpm_mom_poll_epoch(void){return poll_epoch;}
/* Registering and watching rows only requires the live registry. The
 * native ABI still reports readiness of the view through MomApi.ready. */
int vpm_mom_poll_ready(void)
{
    int available=poll_available(),view_ready=available && ready();
    int state=(available?2:0)+(view_ready?1:0);
    if(host.log_lua_ready && state!=poll_ready_logged){
        poll_ready_logged=state;
        host.log_lua_ready(available,view_ready);
    }
    return available;
}

_Static_assert(sizeof(MomViewRow)==304 && offsetof(MomViewRow,label)==48 &&
               offsetof(MomViewRow,choices)==72 && offsetof(MomViewRow,decimals)==288,
               "menu category projection");
int mom_category_rows(int category,MomViewRow *out,int cap){
    int n=0;
    for(int i=0;i<row_count&&n<cap;i++){
        const MomRow *r=rows+i;
        if(r->category!=category)continue;
        MomViewRow *v=out+n++;memset(v,0,sizeof(*v));
        v->option_index=i+1;v->control_id=i+416;v->kind=r->kind;
        v->label=r->label;v->description=r->description;v->choice_count=r->choice_count;
        memcpy(v->choices,r->choice,sizeof(v->choices));
        memcpy(v->choice_text_id,r->choice_text_id,sizeof(v->choice_text_id));
        v->min=r->min;v->max=r->max;v->step=r->step;v->decimals=r->decimals;v->gap=r->gap;
    }
    return n;
}
