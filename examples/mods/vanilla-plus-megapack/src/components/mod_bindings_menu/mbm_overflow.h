#ifndef VPM_MBM_OVERFLOW_H
#define VPM_MBM_OVERFLOW_H
#include "mbm.h"
#include "mbm_overflow_registry.h"
int mbm_overflow_available(void);
void mbm_overflow_start(VpmComponent*);
void mbm_overflow_stop(void);
void mbm_overflow_flush_ui(void);
int mbm_overflow_register_row(const char *id, const char *label, const char *category, const char **error);
int mbm_overflow_known(const char *id);
int mbm_overflow_down(const char *id);
#endif
