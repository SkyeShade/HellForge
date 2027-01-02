#ifndef VPM_MOM_H
#define VPM_MOM_H
#include <stdint.h>
#if defined(_WIN32)
#define MOM_EXPORT __declspec(dllexport)
#else
#define MOM_EXPORT
#endif
#define MOM_OPTIONS 128
#define MOM_CATEGORIES 112
#define MOM_LISTENERS 128
/* Public x64 Windows ABI shared by native and Lua clients. */
typedef struct {
    const char *type,*label,*mod,*mod_id,*description;
    const char *const *choices;
    int32_t choice_count,has_default;
    double default_value;
    int32_t has_min,has_max,has_step;
    double min,max,step;
    int32_t gap;
} MomOption;
typedef void (*MomChanged)(const char *key,double value,void *context);
typedef struct {
    uint32_t version,api_size,option_size,word_0c;
    int (*register_option)(const char *,const MomOption *,const char **error);
    int (*get_value)(const char *,double *optional_out);
    int (*set_value)(const char *,double,const char **error);
    int (*on_change)(const char *,MomChanged,void *);
    int (*ready)(void);
} MomApi;
MOM_EXPORT const MomApi *vpm_mom_api(uint32_t version);
#endif
