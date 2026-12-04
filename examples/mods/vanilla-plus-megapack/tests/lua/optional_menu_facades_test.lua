local root=arg and arg[1] or '.'
local function source(path) local h=assert(io.open(root..'/'..path,'rb'));local v=h:read('*a');h:close();return v end
local bindings=source('src/components/mod_bindings_menu/lua/bindings_facade.lua')
local options=source('src/components/mod_options_menu/lua/options_facade.lua')

local function eq(got,want,m) assert(got==want, m..': '..tostring(got)..' ~= '..tostring(want)) end
local loaded, view, calls, held = false, false, 0, false
local register_backend, watch
local known = {}
local events = {}
local epoch = 1
local binding_provider = {
   version=1, size=56, capacity=36,
   ready=function() return 1 end,
   register_binding=function(id,spec,out)
       register_backend=spec[0].backend
       if register_backend==2 then out[0]='keyboard overflow is not available'; return 0 end
       if id:match('^[#;]') then out[0]='invalid prefix'; return 0 end
       known[id]=true
       return 1
   end,
   is_down=function(id) if known[id] then return held and 1 or 0 else return -1 end end,
   binding_info=function(id,out) if not known[id] then return 0 end out[0].backend=0; out[0].slot=0; return 1 end,
   revision=function() return 1 end
}
local option_rows, registrations = {}, 0
local shimlib = {
   vpm_lua_bindings_get_v1=function(v) if v==1 then return binding_provider end end,
   vpm_mom_poll_epoch=function() return epoch end,
   vpm_mom_poll_ready=function() return 1 end,
   vpm_mom_poll_register=function(key,spec)
      registrations=registrations+1; option_rows[key]={value=spec[0].default_value,kind=spec[0].type=='toggle' and 1 or 2}; return 1
   end,
   vpm_mom_poll_get=function(key,out) if not option_rows[key] then return 0 end out[0]=option_rows[key].value;return option_rows[key].kind end,
   vpm_mom_poll_kind=function(key) return option_rows[key] and option_rows[key].kind or 0 end,
   vpm_mom_poll_set=function(key,v) option_rows[key].value=v;return 1 end,
   vpm_mom_poll_watch=function(key) watch=key; return 1 end,
   vpm_mom_poll_next=function(key,cap,value)
      local entry=table.remove(events,1); if not entry then return 0 end
      key[0],value[0]=entry[1],entry[2]; return 1
   end,
}
shimlib.vpm_mom_poll_register_source=shimlib.vpm_mom_poll_register
local kernel={}
function kernel.vpm_lua_bindings_GetModuleHandleA() return loaded and 1 or nil end
kernel.vpm_mom_GetModuleHandleA=kernel.vpm_lua_bindings_GetModuleHandleA
package.preload.ffi=function()
    return {
       typeof=function() return true end,
       sizeof=function() return 56 end,
       load=function(name) if name=='kernel32' then return kernel end assert(loaded);return shimlib end,
       new=function(typ) if typ:match('^vpm_') then return {[0]={}} else return {} end end,
       string=function(x) if type(x)=='table' then return x[0] else return x end end
    }
end
local compile=loadstring or load
local b=assert(compile(bindings))
local o=assert(compile(options))
local env={update=function(x) calls=calls+1;return 'update:'..x end}
b{env=env}
eq(env.ModBindingsMenu,nil,'Lua binding table should be withheld without provider')
eq(env.update('first'),'update:first','existing update before provider')
loaded=true
for i=1,30 do eq(env.update('wait'),'update:wait','existing update during delayed binding provider publication') end
local api=assert(env.ModBindingsMenu)
eq(api.api,1,'binding API'); eq(api.version,4,'legacy caller version')
local base,total=api.capacity(); eq(base,36,'native capacity'); eq(total,36,'no declared F4 capacity')
eq(api.register_binding('jump','Jump',0,{backend='extended',default='Space'}),true,'legacy Jump uses native under 36')
eq(register_backend,0,'native preferred by automatic legacy request')
eq(api.register_binding('test.overflow','Overflow',0,{backend='overflow'}),false,'explicit overflow unavailable without F4')
eq(api.binding_info('jump').backend,'native','actual backend reflected')
local state={}
eq(api.poll({'jump'},state),true,'poll successful')
eq(state.down[1],false,'initially up')
held=true;api.poll({'jump'},state)
eq(state.pressed[1],true,'tap rising edge')
held=false;api.poll({'jump'},state)
eq(state.released[1],true,'tap falling edge')
o{env=env}
local menu=assert(env.ModOptionsMenu)
eq(menu.api,1,'options API'); eq(menu.version,3,'options version')
eq(menu.register_option('test.ui',{type='toggle',label='Label',default=false}),true,'early option registration before view')
eq(menu.get('test.ui'),false,'boolean false value')
local callback_value='not-delivered'
eq(menu.on_change('test.ui',function(x) callback_value=x end),true,'callback accepted')
eq(watch,'test.ui','callback registered via copied events')
eq(menu.set('test.ui',true),true,'programmatic update accepted')
eq(env.update('before-event'),'update:before-event','original update forwarding')
eq(callback_value,'not-delivered','programmatic write does not fake UI callback')
events={{'test.ui',0}}
eq(env.update('event'),'update:event','existing update kept when delivering real UI event')
eq(callback_value,false,'copied UI boolean event')
epoch=2
eq(menu.ready(),true,'epoch change remains ready')
eq(registrations,2,'accepted registrations replayed to new epoch once')
eq(watch,'test.ui','accepted watches restored')
local foreign={served_by='different'}
local blocked={ModOptionsMenu=foreign,ModBindingsMenu=foreign,update=function() end}
o{env=blocked}; b{env=blocked}
eq(blocked.ModOptionsMenu,foreign,'never replace foreign options provider')
eq(blocked.ModBindingsMenu,foreign,'never replace foreign bindings provider')
print('PASS facade behavior with synthetic FFI seam')
