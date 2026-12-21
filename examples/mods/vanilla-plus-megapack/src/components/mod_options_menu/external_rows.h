#ifndef VPM_STOCK_MOM_EXTERNAL_ROWS_H
#define VPM_STOCK_MOM_EXTERNAL_ROWS_H
#include "external/vpm_mom.h"
typedef struct {
    unsigned kind,category;
    int choice_count,decimals,gap;
    const char *label,*description,*choices[16];
    double min,max,step,value;
} MomExternalRow;
void mom_external_start(void);
void mom_external_stop(void);
int mom_external_count(void);
int mom_external_categories(void);
const char *mom_external_title(int zero_based);
int mom_external_read(int zero_based,MomExternalRow *);
int mom_external_apply(int zero_based,double);
uint32_t mom_external_revision(void);
int mom_external_take_cancel(int zero_based);
#endif
