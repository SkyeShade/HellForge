#include "mom_registry.h"
#include "mom_poll_bridge.h"

#include <assert.h>
#include <stdio.h>
#include <string.h>

static int active_view, store_count;
static int ready(void) {return active_view;}
static const char *current(const char *section,const char *id)
{
    (void)section;
    return strcmp(id,"test.current")==0 ? "true" : NULL;
}
static const char *legacy(const char *id)
{
    return strcmp(id,"test.early")==0 ? "true" : "false";
}
static void store(const char *section,const char *id,const char *value)
{
    (void)section;
    assert(strcmp(id,"test.early")==0);
    assert(strcmp(value,"false")==0 || strcmp(value,"true")==0);
    store_count++;
}

int main(void)
{
    const MomHost host={.ready=ready,.lookup=current,.legacy_lookup=legacy,.store=store};
    const MomOption spec={.type="toggle",.label="Test",.mod_id="test.mod",.has_default=1};
    const char *error=NULL;
    char id[97]={0};
    double value=-1;
    mom_reset();
    assert(!vpm_mom_poll_register("test.early",&spec,&error));
    mom_attach(&host);
    assert(vpm_mom_poll_ready() && !active_view);
    assert(vpm_mom_poll_register("test.early",&spec,&error));
    assert(vpm_mom_poll_register("test.current",&spec,&error));
    assert(vpm_mom_poll_get("test.early",&value)==1 && value==1);
    assert(vpm_mom_poll_get("test.current",&value)==1 && value==1);
    assert(vpm_mom_poll_watch("test.early"));
    assert(vpm_mom_poll_watch("test.early"));
    assert(vpm_mom_poll_set("test.early",0,&error));
    assert(vpm_mom_poll_next(id,sizeof id,&value)==0);
    assert(mom_ui_change(1,1));
    assert(vpm_mom_poll_next(id,sizeof id,&value)==1 && value==1 && strcmp(id,"test.early")==0);
    assert(vpm_mom_poll_next(id,sizeof id,&value)==0);
    assert(store_count==2);
    uint32_t epoch=vpm_mom_poll_epoch();
    mom_reset();
    assert(vpm_mom_poll_epoch()!=epoch);
    assert(!vpm_mom_poll_get("test.early",&value));
    assert(!vpm_mom_poll_next(id,sizeof id,&value));
    puts("PASS: early options, current/legacy settings priority, watch dedup, UI vs write, epoch reset");
}
