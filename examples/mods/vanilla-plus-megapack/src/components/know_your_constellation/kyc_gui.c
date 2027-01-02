/* Route for the forecast panel's game GUI. The built-in renderer or the optional companion can claim it, but
 * only the selected dispatcher may own the panel's GUI handles. Until one attaches, the forecast is logged. */
#include <stddef.h>
#include "kyc_gui.h"
#include "kyc_lua.h"

static const char* NoRoute(void) { return kyc_lua_absent(); }

static const KycGui kNone = {.route = "none", .unavailable = NoRoute};
static const KycGui* g_gui = &kNone;

const KycGui* kyc_gui(void) { return g_gui; }
void kyc_gui_use(const KycGui* gui) { g_gui = gui != NULL ? gui : &kNone; }
int kyc_gui_is_none(void) { return g_gui == &kNone; }
