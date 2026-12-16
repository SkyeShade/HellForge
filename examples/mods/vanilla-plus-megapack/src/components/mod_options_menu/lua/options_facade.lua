-- HD2-Addon: mods/cowboybingus/vpm_options_menu
-- Runs in Bingus Shared Loader's VM. The DLL owns option values and the stock
-- menu. Lua owns its callbacks and polls copied UI events; no callback pointer
-- or Lua VM pointer is passed into the DLL.
local options = ...
if type(options) ~= 'table' then options = {} end
local env = options.env or _G
local previous = rawget(env, 'update')
local old = rawget(env, 'ModOptionsMenu')
if old ~= nil and (type(old) ~= 'table' or old.served_by ~= 'Vanilla Plus Megapack') then return end
if rawget(env, 'VpmLuaOptionsFacade') or type(previous) ~= 'function' then return end

local ffi = require('ffi')
if not pcall(ffi.typeof, 'vpm_mom_poll_option_t') then
    ffi.cdef [[
        typedef struct vpm_mom_poll_option_t {
            const char *type, *label, *mod, *mod_id, *description;
            const char *const *choices;
            int32_t choice_count, has_default;
            double default_value;
            int32_t has_min, has_max, has_step;
            double min, max, step;
            int32_t gap;
        } vpm_mom_poll_option_t;
        int vpm_mom_poll_register(const char *, const vpm_mom_poll_option_t *, const char **);
        int vpm_mom_poll_register_source(const char *, const vpm_mom_poll_option_t *, const char *, const char **);
        int vpm_mom_poll_get(const char *, double *);
        int vpm_mom_poll_kind(const char *);
        int vpm_mom_poll_set(const char *, double, const char **);
        int vpm_mom_poll_watch(const char *);
        int vpm_mom_poll_next(char *, uint32_t, double *);
        uint32_t vpm_mom_poll_epoch(void);
        int vpm_mom_poll_ready(void);
        void *vpm_mom_GetModuleHandleA(const char *name) __asm__("GetModuleHandleA");
    ]]
end
local dll_name = options.dll or 'vanilla_plus_megapack.dll'
local kernel = ffi.load('kernel32')
local state = {state = 'waiting', events_lost = 0}
rawset(env, 'VpmLuaOptionsFacade', state)
local dll, epoch
local registrations, ordered, callbacks, callback_keys = {}, {}, {}, {}
local listener_count = 0
local keybuf, value = ffi.new('char[97]'), ffi.new('double[1]')
local retries, ticks = 0, 0

local function report(message)
    if type(options.log) == 'function' then pcall(options.log, message) end
end
local function evaluate(field)
    if type(field) == 'function' then
        local ok, value = pcall(field)
        if not ok then return nil end
        field = value
    end
    if type(field) == 'string' and not field:find('\0', 1, true) then return field end
end
local function validkey(key)
    return type(key) == 'string' and #key > 0 and #key <= 96 and not key:find('\0', 1, true)
end

local function marshal(def)
    if type(def) ~= 'table' then return nil, 'invalid option registration' end
    local strings = {}
    for _, k in ipairs({'type', 'label', 'mod', 'mod_id', 'description'}) do
        if def[k] ~= nil then
            strings[k] = evaluate(def[k])
            if strings[k] == nil then return nil, 'invalid ' .. k end
        end
    end
    if not strings.label then return nil, 'invalid option registration' end
    local spec = ffi.new('vpm_mom_poll_option_t[1]')
    for k, v in pairs(strings) do spec[0][k] = v end
    local choice_array, choices
    if type(def.choices) == 'table' then
        choices = {}
        for i = 1, 17 do
            if def.choices[i] == nil then break end
            local choice = evaluate(def.choices[i])
            if i <= 16 and not choice then return nil, 'invalid choice' end
            choices[i] = choice or ''
        end
        if #choices ~= 0 then
            choice_array = ffi.new('const char *[?]', #choices)
            for i = 1, #choices do choice_array[i-1] = choices[i] end
            spec[0].choices, spec[0].choice_count = choice_array, #choices
        end
    end
    for _, k in ipairs({'min','max','step'}) do
        if type(def[k]) == 'number' then spec[0]['has_' .. k], spec[0][k] = 1, def[k] end
    end
    if def.default ~= nil then
        spec[0].has_default = 1
        if type(def.default) == 'boolean' then
            spec[0].default_value = def.default and 1 or 0
        elseif type(def.default) == 'number' then
            spec[0].default_value = def.default
        else
            spec[0].default_value = 0/0
        end
    end
    if def.gap == true then spec[0].gap = 1 end
    -- FFI pointers do not own backing Lua strings. Keep both buffers and
    -- resolved texts reachable through the synchronous registration call.
    return {spec = spec, strings = strings, choices = choices, choice_array = choice_array}
end

local function submit(key, def, source)
    local data, why = marshal(def)
    if not data then return false, why end
    local error_text = ffi.new('const char *[1]')
    local ok
    if source then
        ok = dll.vpm_mom_poll_register_source(key, data.spec, source, error_text)
    else
        ok = dll.vpm_mom_poll_register(key, data.spec, error_text)
    end
    local keepalive = data.strings.label -- use the rooted payload after the call
    if keepalive and ok ~= 0 then return true end
    return false, error_text[0] ~= nil and ffi.string(error_text[0]) or 'registration refused'
end

local function refresh_session()
    if not dll then return false end
    local n = tonumber(dll.vpm_mom_poll_epoch())
    if n == 0 then return false end
    if epoch ~= n then
        epoch = n
        for _, key in ipairs(ordered) do
            local a = registrations[key]
            local ok, why = submit(key, a.def, a.source)
            if not ok then report('Options replay refused for ' .. key .. ': ' .. why) end
        end
        for _, key in ipairs(callback_keys) do dll.vpm_mom_poll_watch(key) end
    end
    return true
end
local function optional_source()
    if type(options.option_source) ~= 'function' then return nil end
    local ok, source = pcall(options.option_source)
    if ok and type(source) == 'string' and #source <= 127 and not source:find('\0', 1, true) then
        return source
    end
end
local table_api = {}
table_api.served_by, table_api.api, table_api.version = 'Vanilla Plus Megapack', 1, 3
table_api.max_mods, table_api.max_options = 112, 64
function table_api.register_option(key, def)
    if not validkey(key) then return false, 'invalid option registration' end
    if not refresh_session() then return false, 'Mod Options Menu is not running' end
    local source = optional_source()
    local ok, why = submit(key, def, source)
    if ok then
        if not registrations[key] then
            registrations[key] = {def = def, source = source}
            ordered[#ordered+1] = key
        end
        if callbacks[key] then dll.vpm_mom_poll_watch(key) end
    end
    return ok, why
end
function table_api.get(key)
    if not validkey(key) or not refresh_session() then return nil end
    local kind = dll.vpm_mom_poll_get(key, value)
    if kind == 0 then return nil end
    local result = tonumber(value[0])
    if kind == 1 then return result ~= 0 end
    return result
end
function table_api.set(key, v)
    if not refresh_session() then return false, 'Mod Options Menu is not running' end
    if not validkey(key) then return false, 'unknown option' end
    local kind = dll.vpm_mom_poll_get(key, value)
    if kind == 0 then return false, 'unknown option' end
    if type(v) ~= (kind == 1 and 'boolean' or 'number') then return false, 'invalid value' end
    if kind == 1 then v = v and 1 or 0 end
    local error_text = ffi.new('const char *[1]')
    if dll.vpm_mom_poll_set(key, v, error_text) ~= 0 then return true end
    return false, error_text[0] ~= nil and ffi.string(error_text[0]) or 'refused'
end
function table_api.on_change(key, callback)
    if not validkey(key) or type(callback) ~= 'function' then return false, 'invalid callback' end
    if listener_count >= 128 then return false, 'too many callbacks' end
    if not callbacks[key] then
        callbacks[key] = {}
        callback_keys[#callback_keys+1] = key
    end
    local list = callbacks[key]
    list[#list+1] = callback
    listener_count = listener_count + 1
    if refresh_session() then dll.vpm_mom_poll_watch(key) end
    return true
end
function table_api.ready()
    return refresh_session() and dll.vpm_mom_poll_ready() ~= 0 or false
end

local function attach()
    if kernel.vpm_mom_GetModuleHandleA(dll_name) == nil then
        state.state = 'waiting: pack DLL is not loaded'
        return
    end
    local ok, result = pcall(function()
        local lib = ffi.load(dll_name)
        -- Resolve all exports before publishing or overwriting methods in a table.
        local required = {lib.vpm_mom_poll_register,lib.vpm_mom_poll_register_source,
            lib.vpm_mom_poll_get,lib.vpm_mom_poll_kind,lib.vpm_mom_poll_set,lib.vpm_mom_poll_watch,
            lib.vpm_mom_poll_next,lib.vpm_mom_poll_epoch,lib.vpm_mom_poll_ready}
        if #required ~= 9 then error('Options polling ABI unavailable') end
        return lib
    end)
    if not ok then state.state = 'off: ' .. tostring(result); retries = 60; return end
    local current = rawget(env, 'ModOptionsMenu')
    if current ~= nil and current ~= old then
        state.state = 'off: another Options provider is present'; retries = 60; return
    end
    dll = result
    if old then
        for k, v in pairs(table_api) do old[k] = v end
    else
        rawset(env, 'ModOptionsMenu', table_api)
    end
    state.state = 'attached'
end

local function poll()
    if not refresh_session() or listener_count == 0 then return end
    for _ = 1, 64 do
        local rc = dll.vpm_mom_poll_next(keybuf, 97, value)
        if rc == -2 then
            state.events_lost = state.events_lost + 1
            report('Options UI event queue overflow; retained events will still be delivered')
        elseif rc == 1 then
            local key, raw = ffi.string(keybuf), tonumber(value[0])
            local kind = dll.vpm_mom_poll_kind(key)
            local result = raw
            if kind == 1 then result = raw ~= 0 end
            local list = callbacks[key]
            if kind ~= 0 and list then
                for i = 1, #list do
                    local ok, why = pcall(list[i], result, key)
                    if not ok then report('Options callback failed for ' .. key .. ': ' .. tostring(why)) end
                end
            end
        else return end
    end
end

attach()
if type(previous) == 'function' then
    rawset(env, 'update', function(...)
        if dll then
            local ok, why = pcall(poll)
            if not ok then report('Options poll failed: ' .. tostring(why)) end
        elseif retries < 60 then
            ticks = ticks + 1
            if ticks == 60 then
                ticks, retries = 0, retries + 1
                attach()
            end
        end
        return previous(...)
    end)
end
