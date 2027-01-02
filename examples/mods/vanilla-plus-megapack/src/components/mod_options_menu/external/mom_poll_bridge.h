#ifndef VPM_MOM_POLL_BRIDGE_H
#define VPM_MOM_POLL_BRIDGE_H
#include "vpm_mom.h"

/* Mod-owned polling bridge: callers are serialized with stock MOM on its
 * game thread. Registration data is copied by MOM. No VM or closure retained.
 * One consumer drains all watched events. Re-watch on epoch change.
 * Source is optional display provenance (<= 127 bytes), not authorization. */
MOM_EXPORT int vpm_mom_poll_register(const char *,const MomOption *,const char **);
MOM_EXPORT int vpm_mom_poll_register_source(const char *,const MomOption *,const char *,const char **);
MOM_EXPORT int vpm_mom_poll_get(const char *,double *); /* returns kind or zero */
MOM_EXPORT int vpm_mom_poll_kind(const char *);
MOM_EXPORT int vpm_mom_poll_set(const char *,double,const char **);
MOM_EXPORT int vpm_mom_poll_watch(const char *);
MOM_EXPORT int vpm_mom_poll_next(char *,uint32_t,double *); /* 1 event, 0 empty, -1 bad buffer, -2 overrun */
MOM_EXPORT uint32_t vpm_mom_poll_epoch(void);
MOM_EXPORT int vpm_mom_poll_ready(void);
#endif
