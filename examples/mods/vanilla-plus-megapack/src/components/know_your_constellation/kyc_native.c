/* Forecast's engine-Gui route. The game already owns the Lua VM. Only a successful, outermost protected call from
 * the game executable on the Forecast tick's thread can offer its live main state. No scripts or globals are added. */
#include <limits.h>
#include <math.h>
#include <stddef.h>
#include <stdatomic.h>
#include <stdio.h>
#include <string.h>
#include <windows.h>
#include "kyc_native.h"

typedef struct lua_State lua_State;
typedef int (*LuaCallback)(lua_State*);
typedef int (*PCall)(lua_State*, int, int, int);

/* LuaJIT's Lua 5.1 C ABI. The registry and globals indices are part of that ABI. */
enum { LUA_REGISTRY = -10000, LUA_GLOBALS = -10002, LUA_NUMBER = 3, LUA_STRING = 4, LUA_TABLE = 5, LUA_FUNCTION = 6 };
#define LUA_API(X) \
    X(void, getfield, lua_getfield, (lua_State*, int, const char*)) \
    X(int, gettop, lua_gettop, (lua_State*)) \
    X(void, settop, lua_settop, (lua_State*, int)) \
    X(int, getstack, lua_getstack, (lua_State*, int, void*)) \
    X(void, remove, lua_remove, (lua_State*, int)) \
    X(int, type, lua_type, (lua_State*, int)) \
    X(int, toboolean, lua_toboolean, (lua_State*, int)) \
    X(double, tonumber, lua_tonumber, (lua_State*, int)) \
    X(const char*, tolstring, lua_tolstring, (lua_State*, int, size_t*)) \
    X(const void*, topointer, lua_topointer, (lua_State*, int)) \
    X(void*, touserdata, lua_touserdata, (lua_State*, int)) \
    X(void, pushlightuserdata, lua_pushlightuserdata, (lua_State*, void*)) \
    X(void, pushnil, lua_pushnil, (lua_State*)) \
    X(void, pushvalue, lua_pushvalue, (lua_State*, int)) \
    X(void, pushnumber, lua_pushnumber, (lua_State*, double)) \
    X(void, pushlstring, lua_pushlstring, (lua_State*, const char*, size_t)) \
    X(int, pushthread, lua_pushthread, (lua_State*)) \
    X(void, rawget, lua_rawget, (lua_State*, int)) \
    X(void, rawgeti, lua_rawgeti, (lua_State*, int, int)) \
    X(void, rawset, lua_rawset, (lua_State*, int)) \
    X(int, rawequal, lua_rawequal, (lua_State*, int, int)) \
    X(size_t, objlen, lua_objlen, (lua_State*, int)) \
    X(int, ref, luaL_ref, (lua_State*, int)) \
    X(void, unref, luaL_unref, (lua_State*, int, int)) \
    X(void, call, lua_call, (lua_State*, int, int)) \
    X(int, cpcall, lua_cpcall, (lua_State*, LuaCallback, void*)) \
    X(int, error, lua_error, (lua_State*))

static struct {
#define SLOT(result, name, export, signature) result (*name) signature;
    LUA_API(SLOT)
#undef SLOT
} api;

typedef struct Routine { const char* domain; const char* member; } Routine;
static const Routine ops[] = {
    [KYC_LUA_MAIN_WORLD] = {"Application", "main_world"},
    [KYC_LUA_WORLDS_OP] = {"Application", "worlds"},
    [KYC_LUA_CREATE_GUI] = {"World", "create_screen_gui"},
    [KYC_LUA_DESTROY_GUI] = {"World", "destroy_gui"},
    [KYC_LUA_MATERIAL] = {"Gui", "material"},
    [KYC_LUA_SET_SCALAR] = {"Material", "set_scalar"},
    [KYC_LUA_SET_VECTOR2] = {"Material", "set_vector2"},
    [KYC_LUA_SET_VECTOR4] = {"Material", "set_vector4"},
    [KYC_LUA_SET_TEXTURE] = {"Material", "set_texture"},
    [KYC_LUA_RESOLUTION] = {"Gui", "resolution"},
    [KYC_LUA_TEXT_EXTENTS] = {"Gui", "text_extents"},
    [KYC_LUA_RECT] = {"Gui", "rect"},
    [KYC_LUA_UPDATE_RECT] = {"Gui", "update_rect"},
    [KYC_LUA_TEXT] = {"Gui", "text"},
    [KYC_LUA_UPDATE_TEXT] = {"Gui", "update_text"},
};
static const Routine id_string = {"IdString64", "from_hex"}, vector_x = {"Vector2", "x"};
static const Routine vec2 = {"Vector2", NULL}, vec3 = {"Vector3", NULL}, color = {"Color", NULL};

/* A panel has at most one GUI and one material, with bounded retained primitives. A world list is replaced only
 * after its new references exist, so a recycled registry index cannot look like the previous world. */
#define WORLD_REFS (2 * KYC_LUA_WORLDS + 1)
#define GUI_ITEMS (512 + 256)
static struct {
    int worlds[WORLD_REFS], world_count;
    int items[GUI_ITEMS], item_count;
    int gui, gui_world, material, pending_destroy;
} refs;
static PCall original;
static VpmComponent* owner;
static lua_State* bound;
static char registry_key;
static int ticks, unavailable, probe_allowed;
static _Atomic DWORD tick_thread;
static _Thread_local int depth;
static _Thread_local lua_State* drawing;

static void Pop(lua_State* state) { api.settop(state, -2); }

static void RawGlobal(lua_State* state, const char* name)
{
    api.pushlstring(state, name, strlen(name));
    api.rawget(state, LUA_GLOBALS);
}

/* Leaves just the callable above the previous stack. Stingray's constructors can be callable tables. */
static int PushRoutine(lua_State* state, Routine routine)
{
    int top = api.gettop(state);
    RawGlobal(state, "stingray");
    if (api.type(state, -1) == LUA_TABLE) {
        api.getfield(state, -1, routine.domain);
        api.remove(state, top + 1);
        if (routine.member && api.type(state, -1) == LUA_TABLE) {
            api.getfield(state, -1, routine.member);
            api.remove(state, top + 1);
            if (api.type(state, -1) == LUA_FUNCTION) return 1;
        } else if (!routine.member && (api.type(state, -1) == LUA_FUNCTION || api.type(state, -1) == LUA_TABLE)) {
            return 1;
        }
    }
    api.settop(state, top);
    return 0;
}

static void Require(lua_State* state, Routine routine)
{
    if (PushRoutine(state, routine)) return;
    const char* why = routine.member ? routine.member : routine.domain;
    api.pushlstring(state, why, strlen(why));
    (void)api.error(state); /* the caller is inside lua_cpcall */
}

static void IdString(lua_State* state, const char* hex)
{
    Require(state, id_string);
    api.pushlstring(state, hex, 16);
    api.call(state, 1, 1);
}

static void Vector2(lua_State* state, double x, double y)
{
    Require(state, vec2);
    api.pushnumber(state, x);
    api.pushnumber(state, y);
    api.call(state, 2, 1);
}

static void Colour(lua_State* state, const KycLuaCall* call)
{
    Require(state, color);
    api.pushnumber(state, call->a);
    api.pushnumber(state, call->r);
    api.pushnumber(state, call->g);
    api.pushnumber(state, call->b);
    api.call(state, 4, 1);
}

static void Position(lua_State* state, const KycLuaCall* call)
{
    Require(state, vec3);
    api.pushnumber(state, call->x);
    api.pushnumber(state, call->y);
    api.pushnumber(state, call->z);
    api.call(state, 3, 1);
}

static void ReleaseGui(lua_State* state)
{
    for (int i = 0; i < refs.item_count; i++) api.unref(state, LUA_REGISTRY, refs.items[i]);
    if (refs.material) api.unref(state, LUA_REGISTRY, refs.material);
    if (refs.gui) api.unref(state, LUA_REGISTRY, refs.gui);
    refs.gui = refs.gui_world = refs.material = refs.item_count = refs.pending_destroy = 0;
}

static void DestroyOwnedGui(lua_State* state)
{
    api.rawgeti(state, LUA_REGISTRY, refs.gui_world);
    api.rawgeti(state, LUA_REGISTRY, refs.gui);
    refs.pending_destroy = 1;
    api.call(state, 2, 0);
    ReleaseGui(state);
}

static int WorldRef(lua_State* state, int index)
{
    if (!api.toboolean(state, index)) return 0;
    for (int i = 0; i < refs.world_count; i++) {
        api.rawgeti(state, LUA_REGISTRY, refs.worlds[i]);
        int same = api.rawequal(state, index, -1);
        Pop(state);
        if (same) return refs.worlds[i];
    }
    if (refs.world_count == WORLD_REFS) return 0;
    api.pushvalue(state, index);
    int ref = api.ref(state, LUA_REGISTRY);
    if (ref > 0) refs.worlds[refs.world_count++] = ref;
    return ref > 0 ? ref : 0;
}

static int HasWorld(const double* list, int count, int ref)
{
    for (int i = 0; i < count; i++) if (list[i] == ref) return 1;
    return 0;
}

static int Worlds(lua_State* state, KycLuaCall* call)
{
    api.call(state, 0, 1);
    if (api.type(state, -1) != LUA_TABLE || call->capacity < 0 || call->capacity > KYC_LUA_WORLDS) return -1;
    size_t count = api.objlen(state, -1);
    if (count > (size_t)call->capacity) return -1;
    for (int i = 0; i < (int)count; i++) {
        api.rawgeti(state, -1, i + 1);
        int present = api.toboolean(state, -1);
        Pop(state);
        if (!present) return -1;
    }
    int previous_count = refs.world_count;
    for (int i = 0; i < (int)count; i++) {
        api.rawgeti(state, -1, i + 1);
        int ref = WorldRef(state, api.gettop(state));
        Pop(state);
        if (!ref) {
            while (refs.world_count > previous_count) api.unref(state, LUA_REGISTRY, refs.worlds[--refs.world_count]);
            return -1;
        }
        call->refs[i] = (double)ref;
    }
    /* A missing world owns its own destruction. Drop the references without touching its former GUI. */
    if (refs.gui && !HasWorld(call->refs, (int)count, refs.gui_world)) ReleaseGui(state);
    int kept = 0;
    for (int i = 0; i < refs.world_count; i++) {
        int ref = refs.worlds[i];
        if (HasWorld(call->refs, (int)count, ref)) refs.worlds[kept++] = ref;
        else api.unref(state, LUA_REGISTRY, ref);
    }
    refs.world_count = kept;
    if (refs.pending_destroy) {
        Require(state, ops[KYC_LUA_DESTROY_GUI]);
        DestroyOwnedGui(state);
    }
    return (int)count;
}

static int Extents(lua_State* state, KycLuaCall* call)
{
    api.rawgeti(state, LUA_REGISTRY, refs.gui);
    api.pushlstring(state, call->text, call->length);
    IdString(state, call->id[0]);
    api.pushnumber(state, call->size);
    api.call(state, 4, 3);
    int first = api.gettop(state) - 2, got = 0;
    for (int i = 0; i < 3; i++) {
        if (!api.toboolean(state, first + i)) continue;
        Require(state, vector_x);
        api.pushvalue(state, first + i);
        api.call(state, 1, 1);
        if (api.type(state, -1) == LUA_NUMBER) {
            double value = api.tonumber(state, -1);
            if (isfinite(value)) { call->out[i] = value; got |= 1 << i; }
        }
        Pop(state);
    }
    return got;
}

static int Primitive(lua_State* state, KycLuaCall* call, int text, int update)
{
    if (!update && refs.item_count == GUI_ITEMS) return 0;
    api.rawgeti(state, LUA_REGISTRY, refs.gui);
    int argc = 1;
    if (update) {
        int found = 0;
        for (int i = 0; i < refs.item_count; i++) if (call->item == refs.items[i]) { found = refs.items[i]; break; }
        if (!found) return 0;
        api.rawgeti(state, LUA_REGISTRY, found);
        argc++;
    }
    if (text) {
        api.pushlstring(state, call->text, call->length);
        IdString(state, call->id[0]);
        api.pushnumber(state, call->size);
        IdString(state, call->id[1]);
        Position(state, call);
        argc += 5;
    } else {
        Position(state, call);
        Vector2(state, call->w, call->h);
        argc += 2;
    }
    Colour(state, call);
    api.call(state, argc + 1, !update);
    if (update) return 1;
    if (!api.toboolean(state, -1)) return 0;
    int ref = api.ref(state, LUA_REGISTRY);
    if (ref <= 0) return 0;
    refs.items[refs.item_count++] = ref;
    call->item = ref;
    return 1;
}

static int MaterialArg(lua_State* state, KycLuaCall* call)
{
    if (!refs.material || call->item != refs.material) return 0;
    api.rawgeti(state, LUA_REGISTRY, refs.material);
    IdString(state, call->id[0]);
    switch (call->op) {
        case KYC_LUA_SET_SCALAR: api.pushnumber(state, call->value); break;
        case KYC_LUA_SET_VECTOR2: Vector2(state, call->x, call->y); break;
        case KYC_LUA_SET_VECTOR4: Colour(state, call); break;
        case KYC_LUA_SET_TEXTURE: IdString(state, call->id[1]); break;
        default: return 0;
    }
    api.call(state, 3, 0);
    return 1;
}

static int EngineCall(lua_State* state, KycLuaCall* call)
{
    if (call->op < KYC_LUA_MAIN_WORLD || call->op > KYC_LUA_UPDATE_TEXT) return 0;
    Require(state, ops[call->op]);
    switch (call->op) {
        case KYC_LUA_MAIN_WORLD:
            api.call(state, 0, 1);
            call->world = WorldRef(state, api.gettop(state));
            return call->world != 0;
        case KYC_LUA_WORLDS_OP: return Worlds(state, call);
        case KYC_LUA_CREATE_GUI: {
            if (refs.gui) return 0;
            int world = 0;
            for (int i = 0; i < refs.world_count; i++) if (refs.worlds[i] == call->world) { world = refs.worlds[i]; break; }
            if (!world) return 0;
            api.rawgeti(state, LUA_REGISTRY, world);
            api.pushlstring(state, "scale", 5);
            api.pushnumber(state, 1);
            api.pushnumber(state, 1);
            api.call(state, 4, 1);
            if (!api.toboolean(state, -1)) return 0;
            int gui = api.ref(state, LUA_REGISTRY);
            if (gui <= 0) return 0;
            call->gui = refs.gui = gui;
            refs.gui_world = world;
            return 1;
        }
        case KYC_LUA_RESOLUTION:
            api.call(state, 0, 2);
            if (api.type(state, -2) != LUA_NUMBER || api.type(state, -1) != LUA_NUMBER) return 0;
            call->w = api.tonumber(state, -2);
            call->h = api.tonumber(state, -1);
            return isfinite(call->w) && isfinite(call->h) && call->w > 0 && call->h > 0;
        case KYC_LUA_SET_SCALAR: case KYC_LUA_SET_VECTOR2: case KYC_LUA_SET_VECTOR4: case KYC_LUA_SET_TEXTURE:
            return MaterialArg(state, call);
        default: break;
    }
    if (!refs.gui || call->gui != refs.gui) return 0;
    switch (call->op) {
        case KYC_LUA_DESTROY_GUI:
            if (call->world != refs.gui_world) return 0;
            DestroyOwnedGui(state);
            return 1;
        case KYC_LUA_MATERIAL: {
            api.rawgeti(state, LUA_REGISTRY, refs.gui);
            IdString(state, call->id[0]);
            api.call(state, 2, 1);
            if (!api.toboolean(state, -1)) return 0;
            int material = api.ref(state, LUA_REGISTRY);
            if (material <= 0) return 0;
            if (refs.material) api.unref(state, LUA_REGISTRY, refs.material);
            call->item = refs.material = material;
            return 1;
        }
        case KYC_LUA_TEXT_EXTENTS: return Extents(state, call);
        case KYC_LUA_RECT: return Primitive(state, call, 0, 0);
        case KYC_LUA_UPDATE_RECT: return Primitive(state, call, 0, 1);
        case KYC_LUA_TEXT: return Primitive(state, call, 1, 0);
        case KYC_LUA_UPDATE_TEXT: return Primitive(state, call, 1, 1);
        default: return 0;
    }
}

typedef struct Request { KycLuaCall* call; int result; } Request;
static int RunCall(lua_State* state)
{
    Request* request = api.touserdata(state, 1);
    request->result = EngineCall(state, request->call);
    return 0;
}

static int DispatchNative(KycLuaCall* call)
{
    if (!drawing || drawing != bound) return 0;
    Request request = {call, 0};
    int top = api.gettop(drawing);
    int status = api.cpcall(drawing, RunCall, &request);
    if (status) {
        const char* error = api.type(drawing, -1) == LUA_STRING ? api.tolstring(drawing, -1, NULL) : NULL;
        snprintf(call->error, sizeof call->error, "%s", error ? error : "engine Gui raised a non-string error");
        request.result = KYC_LUA_RAISED;
    }
    api.settop(drawing, top);
    return request.result;
}

typedef struct Observation { const void* function; int update, valid; } Observation;

static int IsUpdate(lua_State* state, Observation* observation)
{
    RawGlobal(state, "update");
    int match = api.type(state, -1) == LUA_FUNCTION && api.topointer(state, -1) == observation->function;
    Pop(state);
    observation->update = match;
    return match;
}

static int Probe(lua_State* state)
{
    Observation* observation = api.touserdata(state, 1);
    if (!api.pushthread(state) || !IsUpdate(state, observation)) return 0;
    for (int i = KYC_LUA_MAIN_WORLD; i <= KYC_LUA_UPDATE_TEXT; i++) {
        if (!PushRoutine(state, ops[i])) return 0;
        Pop(state);
    }
    const Routine extras[] = {id_string, vector_x, vec2, vec3, color};
    for (size_t i = 0; i < sizeof extras / sizeof extras[0]; i++) {
        if (!PushRoutine(state, extras[i])) return 0;
        Pop(state);
    }
    api.pushlightuserdata(state, &registry_key);
    api.pushlightuserdata(state, &registry_key);
    api.rawset(state, LUA_REGISTRY);
    observation->valid = 1;
    return 0;
}

static int CheckState(lua_State* state)
{
    Observation* observation = api.touserdata(state, 1);
    if (!IsUpdate(state, observation)) return 0;
    api.pushlightuserdata(state, &registry_key);
    api.rawget(state, LUA_REGISTRY);
    observation->valid = api.touserdata(state, -1) == &registry_key;
    return 0;
}

static int RefreshPendingGui(lua_State* state)
{
    KycLuaCall worlds = {.op = KYC_LUA_WORLDS_OP, .capacity = KYC_LUA_WORLDS};
    (void)EngineCall(state, &worlds);
    return 0;
}

static int Release(lua_State* state)
{
    /* Retry failed panel cleanup only with a fresh world list for this same VM. */
    if (refs.gui) {
        KycLuaCall worlds = {.op = KYC_LUA_WORLDS_OP, .capacity = KYC_LUA_WORLDS};
        if (EngineCall(state, &worlds) < 0) return 0;
        if (refs.gui) {
            Require(state, ops[KYC_LUA_DESTROY_GUI]);
            DestroyOwnedGui(state);
        }
    }
    for (int i = 0; i < refs.world_count; i++) api.unref(state, LUA_REGISTRY, refs.worlds[i]);
    api.pushlightuserdata(state, &registry_key);
    api.pushnil(state);
    api.rawset(state, LUA_REGISTRY);
    *(int*)api.touserdata(state, 1) = 1;
    return 0;
}

static int Protected(lua_State* state, LuaCallback callback, void* user)
{
    int top = api.gettop(state);
    int ok = api.cpcall(state, callback, user) == 0;
    api.settop(state, top);
    return ok;
}

static void Forget(void)
{
    bound = NULL;
    memset(&refs, 0, sizeof refs);
    kyc_lua_detach_native();
}

static int GameCaller(uintptr_t caller)
{
    uintptr_t exe = vpm_exe();
    return exe && caller >= exe && caller - exe < vpm_exe_size();
}

static void Observe(lua_State* state, uintptr_t caller, const void* function)
{
    if (!state || !function || !GameCaller(caller)) return;
    int active = vpm_running(owner);
    if (!bound && (!active || kyc_lua_has_dispatch() || !probe_allowed)) return;
    if (bound && (bound != state || (!kyc_lua_bridge()->work && active && !refs.pending_destroy))) return;
    /* LuaJIT writes a lua_Debug activation record. Only the boolean answer matters; the aligned scratch space is
     * larger than the LuaJIT 2.1 record. Unwound, outermost engine calls have no active Lua frame. */
    union { max_align_t alignment; unsigned char scratch[256]; } frame;
    if (api.getstack(state, 0, &frame)) return;
    Observation observation = {function, 0, 0};
    if (!bound) {
        int protected = Protected(state, Probe, &observation);
        if (observation.update) probe_allowed = 0;
        if (protected && observation.valid && kyc_lua_attach_native(DispatchNative)) bound = state;
        return;
    }
    if (!Protected(state, CheckState, &observation) || !observation.update) return;
    if (!observation.valid) { Forget(); return; } /* the address has been reused by a new VM */
    if (active && refs.pending_destroy && !kyc_lua_bridge()->work)
        (void)Protected(state, RefreshPendingGui, NULL);
    drawing = state;
    if (kyc_lua_bridge()->work) vpm_kyc_lua_apply();
    drawing = NULL;
    if (!active) {
        int cleared = 0;
        if (Protected(state, Release, &cleared) && cleared) Forget();
    }
}

typedef struct HostCall { lua_State* state; uintptr_t caller; int nargs; const void* function; } HostCall;

static void IdentifyFunction(void* arg)
{
    HostCall* call = arg;
    int index = -call->nargs - 1;
    if (call->nargs < api.gettop(call->state) && api.type(call->state, index) == LUA_FUNCTION)
        call->function = api.topointer(call->state, index);
}

static void ObserveCall(void* arg)
{
    HostCall* call = arg;
    Observe(call->state, call->caller, call->function);
}

static int NativePCall(lua_State* state, int nargs, int nresults, int errfunc)
{
    uintptr_t caller = (uintptr_t)__builtin_extract_return_addr(__builtin_return_address(0));
    if (depth || !state || !GameCaller(caller) ||
        atomic_load_explicit(&tick_thread, memory_order_relaxed) != GetCurrentThreadId())
        return original(state, nargs, nresults, errfunc);
    HostCall call = {state, caller, nargs, NULL};
    int interested = bound ? bound == state && (kyc_lua_bridge()->work || refs.pending_destroy || !vpm_running(owner)) :
        probe_allowed && vpm_running(owner) && !kyc_lua_has_dispatch();
    if (!interested || nargs < 0 || nargs == INT_MAX) return original(state, nargs, nresults, errfunc);
    depth = 1;
    (void)vpm_guarded(owner, IdentifyFunction, &call);
    int result = original(state, nargs, nresults, errfunc);
    if (call.function && result == 0) (void)vpm_guarded(owner, ObserveCall, &call);
    drawing = NULL;
    depth = 0;
    return result;
}

void kyc_native_begin(void) { ticks = 0; probe_allowed = 0; }

void kyc_native_tick(VpmComponent* self)
{
    atomic_store_explicit(&tick_thread, GetCurrentThreadId(), memory_order_relaxed);
    probe_allowed = 1;
    if (original || unavailable || kyc_lua_has_dispatch()) return;
    if (ticks++ % 30 != 0) return;
    if (!vpm_module_export("lua51.dll", "lua_pcall")) {
        if (ticks < 301) return;
        unavailable = 1;
        vpm_log(self, "built-in Forecast unavailable: the game's Lua module did not become ready");
        return;
    }
    const char* missing = NULL;
#define RESOLVE(result, name, symbol, signature) \
    api.name = (result (*) signature)vpm_module_export("lua51.dll", #symbol); \
    if (!api.name && !missing) missing = #symbol;
    LUA_API(RESOLVE)
#undef RESOLVE
    if (missing) {
        unavailable = 1;
        vpm_log(self, "built-in Forecast unavailable: the game's Lua is missing %s", missing);
        return;
    }
    owner = self;
    /* Observe the engine caller before standard-priority hooks add their own call frames. They still run through
     * original. The pack owns this hook until unload so switch-off can clear its GUI on the next safe call. */
    const int32_t forecast_priority = 10;
    if (!vpm_hook_export(vpm_pack(), "lua51.dll", "lua_pcall", "48 89 5C 24 08 57 48 83 EC 20 8B 59 08 4C 8B D1 0F B6 7B 7D 40 80 E7 F0",
                         (void*)NativePCall, (void**)&original, forecast_priority)) {
        unavailable = 1;
        vpm_log(self, "built-in Forecast unavailable: the game Lua hook was refused");
    }
}
