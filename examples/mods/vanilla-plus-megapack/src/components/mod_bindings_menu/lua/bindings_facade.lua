-- HD2-Addon: mods/cowboybingus/vpm_bindings_menu
-- Client of the native registry and its optional keyboard overflow.
local options = ...
if type(options) ~= 'table' then options = {} end
local env = options.env or _G
if rawget(env, 'ModBindingsMenu') ~= nil then return end

local ffi = require('ffi')
if not pcall(ffi.typeof, 'vpm_lua_bindings_v1_t') then
    ffi.cdef [[
        typedef struct {
            const char *label;
            uint32_t label_id, padding;
            const char *category;
            uint32_t slot, backend;
        } vpm_lua_binding_spec_t;
        typedef struct {
            uint32_t backend, slot, reserved[2];
        } vpm_lua_binding_info_t;
        typedef struct {
            uint32_t version, size, capacity, padding;
            int32_t (*register_binding)(const char *, const vpm_lua_binding_spec_t *, const char **);
            int32_t (*is_down)(const char *);
            int32_t (*binding_info)(const char *, vpm_lua_binding_info_t *);
            uint32_t (*revision)(void);
            int32_t (*ready)(void);
        } vpm_lua_bindings_v1_t;
        const vpm_lua_bindings_v1_t *vpm_lua_bindings_get_v1(uint32_t) __asm__("vpm_mbm_api");
        uint32_t vpm_mbm_total_capacity(void);
        void *vpm_lua_bindings_GetModuleHandleA(const char *) __asm__("GetModuleHandleA");
    ]]
end

local ok, kernel = pcall(ffi.load, 'kernel32')
if not ok then return end
local dll_name = 'vanilla_plus_megapack.dll'
local dll, module
local lookup_error = 'Mod Bindings Menu is not running'
local function provider()
    local handle = kernel.vpm_lua_bindings_GetModuleHandleA(dll_name)
    if handle == nil then dll, module = nil, nil; return nil end
    if handle ~= module or not dll then
        local loaded, result = pcall(function()
            local lib = ffi.load(dll_name)
            return {lib=lib, get=lib.vpm_lua_bindings_get_v1}
        end)
        if not loaded then return nil end
        dll, module = result, handle
    end
    local native = dll.get(1)
    if native == nil or native.version ~= 1 or
       native.size < ffi.sizeof('vpm_lua_bindings_v1_t') or
       native.register_binding == nil or native.is_down == nil or native.ready == nil or
       native.binding_info == nil or native.revision == nil then return nil end
    return native
end
local function checked_string(v, limit)
    if type(v) ~= 'string' or #v == 0 or #v > limit or v:find('\0',1,true) then return nil end
    return v
end
local function display(v, limit)
    if type(v) == 'function' then
        local success, result = pcall(v)
        if not success then return nil end
        v = result
    end
    return checked_string(v, limit)
end

-- Version 4's Lua callers may declare an extended/default preference. The
-- 0.2.1 DLL accepted the declaration but allocated a normal, rebindable
-- native action. Do not write a default over a saved choice or explicit clear.
local m = {api=1, version=4, served_by='Vanilla Plus Megapack',
    extended={devices={'keyboard','mouse','controller'}, triggers={'press','release','hold'}, count=0}}
function m.register_binding(id, label, slot, opt)
    if not checked_string(id,96) then return false,'invalid binding ID' end
    if opt ~= nil and type(opt) ~= 'table' then return false,'invalid binding options' end
    opt = opt or {}
    if opt.backend ~= nil and opt.backend ~= 'native' and opt.backend ~= 1
       and opt.backend ~= 'auto' and opt.backend ~= 0 and opt.backend ~= 'overflow'
       and opt.backend ~= 'extended' then
        return false,'binding backend is not supported by the native menu'
    end
    if opt.default ~= nil and type(opt.default) ~= 'string' and type(opt.default) ~= 'table' then
        return false,'invalid binding default'
    end
    if opt.backend == 'overflow' and opt.default ~= nil then
        return false,'overflow defaults are not supported'
    end
    local category = opt.category == nil and 'MODS' or display(opt.category,64)
    label = display(label,127)
    if not label or not category then return false,'invalid binding label or category' end
    if slot == nil then slot = 0 end
    if type(slot) ~= 'number' or slot < 0 or slot > 7 or slot % 1 ~= 0 then
        return false,'invalid native binding slot'
    end
    local native = provider()
    if not native then return false,lookup_error end
    local spec, error_text = ffi.new('vpm_lua_binding_spec_t[1]'), ffi.new('const char *[1]')
    local backend = (opt.backend == 'native' or opt.backend == 1 or slot ~= 0) and 1 or 0
    if opt.backend == 'overflow' then
       if slot ~= 0 then return false, 'keyboard overflow does not take a native slot' end
       backend = 2
    end
    spec[0].label, spec[0].category, spec[0].slot, spec[0].backend = label, category, slot, backend
    local rc = native.register_binding(id,spec,error_text)
    -- Keep the Lua strings reachable across the synchronous FFI call.
    if rc == 1 and #label > 0 and #category > 0 then return true end
    return false,error_text[0] ~= nil and ffi.string(error_text[0]) or 'native registration refused'
end
function m.ready()
    local native = provider()
    return native ~= nil and native.ready() == 1
end
function m.is_down(id)
    local native = checked_string(id,96) and provider()
    if not native then return nil end
    local rc = native.is_down(id)
    if rc == 1 then return true end
    if rc == 0 then return false end
end
function m.binding_info(id)
    local native = checked_string(id,96) and provider()
    if not native then return nil end
    local buf = ffi.new('vpm_lua_binding_info_t[1]')
    if native.binding_info(id,buf) ~= 1 then return nil end
    local backend=tonumber(buf[0].backend)
    return {backend=backend==1 and 'overflow' or 'native',slot=tonumber(buf[0].slot)}
end
function m.revision()
    local native = provider()
    return native and tonumber(native.revision()) or 0
end
function m.capacity()
    local native=provider()
    if not native then return 0,0 end
    local base=tonumber(native.capacity)
    local ok,total=pcall(function() return tonumber(dll.lib.vpm_mbm_total_capacity()) end)
    return base,(ok and total) or base
end
-- Legacy callers read these methods alongside register_binding/is_down.
-- Native actions are edited in the native menu. Just like 0.2.1, the
-- software extended-binding getter and setter do not manage a native row.
function m.binding() return nil end
function m.set_binding() return false,'not an extended binding' end
local poll_count = setmetatable({}, {__mode='k'})
local poll_fields = {'down','pressed','released','last'}
function m.poll(ids, state)
    if type(ids) ~= 'table' or type(state) ~= 'table' then
        return false,'invalid poll arguments'
    end
    for _, name in ipairs(poll_fields) do
        if state[name] ~= nil and type(state[name]) ~= 'table' then
            return false,'invalid poll arguments'
        end
    end
    for _, name in ipairs(poll_fields) do
        if state[name] == nil then state[name] = {} end
    end
    local down, pressed, released, last = state.down,state.pressed,state.released,state.last
    for i = 1,#ids do
        local current = m.is_down(ids[i])
        local prior = last[i] == true
        down[i] = current
        pressed[i] = current == true and not prior
        released[i] = current == false and prior
        last[i] = current
    end
    for i = #ids + 1, (poll_count[state] or 0) do
        down[i], pressed[i], released[i], last[i] = nil,nil,nil,nil
    end
    poll_count[state] = #ids
    return true
end
-- Do not advertise a callable table before the native ABI is present.
-- Legacy clients such as Jump stop retrying after one refusal on a table.
-- Delayed publication leaves them free to see, and try, the first provider.
local function publish()
    if rawget(env,'ModBindingsMenu') ~= nil then return true end
    if not provider() then return false end
    rawset(env,'ModBindingsMenu',m)
    return true
end
if not publish() then
    local previous = rawget(env,'update')
    if type(previous) == 'function' then
        local waiting, ticks = true, 29
        rawset(env,'update',function(...)
            if waiting then
                ticks = ticks + 1
                if ticks == 30 then
                    waiting, ticks = not publish(), 0
                end
            end
            return previous(...)
        end)
    end
end
