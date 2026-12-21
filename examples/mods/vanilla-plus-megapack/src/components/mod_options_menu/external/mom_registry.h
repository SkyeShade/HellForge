#ifndef MOM_REGISTRY_H
#define MOM_REGISTRY_H
#include "vpm_mom.h"
/* Owned registry data, separate from live UI rows. */
typedef struct {
    char key[97]; int32_t kind;
    const char *label,*description; int32_t choice_count;
    const char *choice[16]; uint32_t choice_text_id[16];
    double min,max,step; int32_t decimals,gap;
    double default_value,value; int32_t category;
} MomRow;
typedef struct { char mod_id[65],source[128]; const char *label; } MomCategory;
typedef struct {
    const char *key, *type,*label,*mod,*mod_id,*source,*description;
    const char *choices[17];
    int32_t choice_count,has_default,toggle_default;
    double default_value; int32_t has_min,has_max,has_step;
    double min,max,step; int32_t gap;
    uint32_t label_ref,description_ref,mod_ref,choice_ref[16];
} MomRegistration;
/* I/O, settings migration and external engine state belong to the host. */
typedef struct {
    int (*unloading)(void),(*ready)(void);
    const char *(*lookup)(const char *section,const char *key);
    const char *(*legacy_lookup)(const char *key);
    void (*store)(const char *section,const char *key,const char *value);
    void (*flush)(void);
    void (*clear_pending)(unsigned option_zero_based);
    void (*native_change)(MomChanged,const char *,double,void *);
    void (*lua_change)(uint32_t,const char *,int kind,double);
    void (*log_omission)(const char *,const char *);
    void (*log_lua_registration)(const char *key,const char *refusal);
    void (*log_lua_ready)(int registry_ready,int view_ready);
    const char *(*intern)(const char *); /* optional shared intern pool */
    const char *(*caller_module)(const void *return_address); /* Windows module path */
} MomHost;
/* Data-only 304-byte row supplied to the menu builder; no drawing/engine calls. */
typedef struct {
    unsigned char prefix[16]; int32_t control_id,reserved_14,option_index;
    unsigned char reserved_1c[12]; int32_t kind; const char *label,*description;
    int32_t choice_count;const char *choices[16]; uint32_t choice_text_id[16];
    double min,max,step;int32_t decimals,gap; unsigned char reserved_128[8];
} MomViewRow;
int mom_category_rows(int category,MomViewRow *output,int capacity);
void mom_attach(const MomHost *);
void mom_reset(void);
int mom_register(const MomRegistration *,const char **error);
void mom_rebuild(void);
int mom_relocalize(const char *(*lookup)(uint32_t ref));
void mom_forget_lua_refs(void);
int mom_set_lua_refs(const MomRegistration *,int newly_registered);
int mom_on_lua_change(const char *,uint32_t ref);
int mom_ui_change(int one_based_index,double value);
int mom_row_count(void),mom_category_count(void);
uint32_t mom_generation(void);
const MomRow *mom_row(int one_based_index);
const MomCategory *mom_category(int zero_based_index);
int mom_kind(const char *key);
int mom_parse_value(const MomRow *,const char *input,double *out);
#endif
