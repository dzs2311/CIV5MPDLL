import ctypes as c, pathlib as p, xml.etree.ElementTree as et
d=c.CDLL(str(p.Path('BuildTemp/floodlab-server/bin/lua51_x64.dll').resolve()))
d.luaL_newstate.restype=c.c_void_p
L=c.c_void_p(d.luaL_newstate())
d.luaL_openlibs(L)
d.lua_tolstring.restype=c.c_char_p
root=p.Path('../GreatRiver/Build/SP Great River (v 1)/Lua')
ids=[e.get('ID') for e in et.parse(root/'SPGRFloodLab.xml').iter() if e.get('ID')]
code="""
Controls={}
for id in string.gmatch('%s','%%S+') do
 Controls[id]={SetHide=function(self,b) self.hidden=b end,IsHidden=function(self)return self.hidden end,
 SetValue=function() end,SetText=function() end,RegisterCallback=function(self,k,f) self.click=f end,
 RegisterSliderCallback=function(self,f) self.slide=f end}
end
Game={IsGameMultiPlayer=function()return false end,GetActiveTeam=function()return 1 end,
 SPFloodLab=function(...) sent={...};return 2 end}
GameInfoTypes={FEATURE_SP_GREAT_RIVER=9}
Mouse={eLClick=1}
MouseEvents={LButtonUp=2,RButtonUp=3}
KeyEvents={KeyDown=4}
UI={GetMouseOverHex=function()return 10,20 end}
Map={GetPlot=function()return {IsVisible=function()return true end,GetFeatureType=function()return 9 end,
 GetX=function()return 10 end,GetY=function()return 20 end} end}
ContextPtr={SetInputHandler=function(self,f) input=f end,SetUpdate=function(self,f) tick=f end}
LuaEvents={AdditionalInformationDropdownGatherEntries={Add=function(f)local e={};f(e);togglePanel=e[1].call end},
 RequestRefreshAdditionalInformationDropdownEntries=function()end}
Events={GameplaySetActivePlayer={Add=function(f) swap=f end}}
""" % ' '.join(ids)
code+=(root/'SPGRFloodLab.lua').read_text(encoding='utf-8-sig')
code+="""
togglePanel();Controls.Pick.click();assert(input(2))
Controls.Rise.slide(.6);assert(sent[1]==10 and sent[2]==20 and sent[3]==150)
Controls.Preset2.click();tick(10);assert(sent[3]==200 and sent[4]==4)
Controls.Pause.click();tick(8);assert(sent[3]==200)
Controls.Pause.click();tick(12);assert(sent[3]==0)
Controls.Time.slide(.5);assert(sent[3]==200)
Controls.Close.click();assert(sent[3]==0 and Controls.Panel.hidden)
"""
if d.luaL_loadstring(L,code.encode()) or d.lua_pcall(L,0,0,0):
 raise RuntimeError(d.lua_tolstring(L,-1,None))
print('Lua UI mock OK')
