#ifndef VPM_LEGACY_MENU_PARSE_H
#define VPM_LEGACY_MENU_PARSE_H
#include <string.h>
/* Standalone stores are line-oriented. Parse only complete canonical rows. */
static inline int vpm_legacy_menu_split(char *line, size_t max_key, const char **key, const char **rest)
{
    line[strcspn(line, "\r\n")] = 0;
    char *sep = strchr(line, '\t');
    if (!sep || sep == line || (size_t)(sep - line) > max_key || !sep[1]) return 0;
    for (const char *p=line; p<sep; ++p)
        if ((unsigned char)*p < 32 || (unsigned char)*p == 127) return 0;
    *sep=0; *key=line; *rest=sep+1; return 1;
}
static inline int vpm_legacy_option_line(char *line, const char **key, const char **value)
{
    if (!vpm_legacy_menu_split(line,96,key,value) || strlen(*value)>31 || strchr(*value,'\t')) return 0;
    return 1;
}
static inline int vpm_legacy_binding_line(char *line, const char **key, const char **value)
{
    if (!vpm_legacy_menu_split(line,127,key,value) || strncmp(*value,"set\t",4)) return 0;
    *value += 4;
    return **value && strlen(*value)<=1019 && !strchr(*value,'\t');
}
#endif
