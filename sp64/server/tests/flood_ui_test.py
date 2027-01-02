import ctypes as c, pathlib as p, xml.etree.ElementTree as et
d=c.CDLL(str(p.Path('BuildTemp/floodlab-server/bin/lua51_x64.dll').resolve()))
d.luaL_newstate.restype=c.c_void_p
L=c.c_void_p(d.luaL_newstate())
d.luaL_openlibs(L)
d.lua_tolstring.restype=c.c_char_p
root=p.Path('../GreatRiver/SP Great River/UI/FloodLab')
ids=[e.get('ID') for e in et.parse(root/'SPGRFloodLab.xml').iter() if e.get('ID')]
code="""
Controls={}
for id in string.gmatch('%s','%%S+') do
 Controls[id]={SetHide=function(self,b) self.hidden=b end,IsHidden=function(self)return self.hidden end,
 SetValue=function() end,SetText=function() end,RegisterCallback=function(self,k,f) self.click=f end,
 RegisterSliderCallback=function(self,f) self.slide=f end}
end
local water,riverMode=2400,2400
local wetMode=2400
local style=2400
local fresh=2400
Keys={W=87,F=70,R=82,L=76}
UIManager={GetControl=function()return true end,GetShift=function()return true end}
Game={IsGameMultiPlayer=function()return false end,GetActiveTeam=function()return 1 end,
 SPFloodLab=function(...) local x,y,op=...
 if x==36036 then if op==1 then wetMode=2402 elseif op==0 then wetMode=2400 end return wetMode end
 if x==35035 then return 35035 end
 if x==32032 and y==32032 then
   if op==1 then style=2402 elseif op==0 then style=2400 end
   return style
 end
 if x==33033 and y==33033 then
   if op==1 then fresh=2401 elseif op==0 then fresh=2400 end
   return fresh
 end
 if x==31031 and y==31031 then
   if op==1 then riverMode=2401 elseif op==0 then riverMode=2400 end
   return riverMode
 end
 if x==24024 and y==24024 then
   if op==1 then water=2401 elseif op==0 then water=2400 end
   return water
 end
 sent={...};if sent[1]==-1 then cleared=true end;return 2 end}
GameInfoTypes={FEATURE_SP_GREAT_RIVER=9}
Mouse={eLClick=1}
MouseEvents={LButtonUp=2,RButtonUp=3}
KeyEvents={KeyDown=4,KeyUp=5}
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
togglePanel();assert(not Controls.Ocean.hidden)
Controls.Ocean.click();assert(water==2401)
water=2402;tick(.4);Controls.River.click();assert(riverMode==2401 and water==2402)
riverMode=2402;tick(.4);Controls.Fresh.click();assert(fresh==2401)
fresh=2402;tick(.4);Controls.Close.click();assert(fresh==2402)
assert(input(4,76));assert(input(4,76));assert(fresh==2400);input(5,76);assert(water==2402 and riverMode==2402)
assert(input(4,82));assert(input(4,82));assert(riverMode==2400 and water==2402)
input(5,82)
assert(input(4,87));assert(input(4,87));assert(water==2400)
input(5,87);togglePanel();Controls.Pick.click();assert(input(2))
Controls.Rise.slide(.6);assert(sent[1]==10 and sent[2]==20 and sent[3]==150)
Controls.FloodStyle.click();assert(style==2402 and sent[3]==150)
Controls.FloodStyle.click();assert(style==2400 and sent[3]==150)
Controls.Ocean.click();assert(water==2401 and sent[3]==150);water=2402;Controls.Preset4.click();tick(10);assert(sent[3]==246 and sent[4]==4)
Controls.Pause.click();tick(8);assert(sent[3]==246)
cleared=false
Controls.Pause.click();tick(12);assert(sent[3]==0 and sent[1]==10 and not cleared)
Controls.Time.slide(.5);assert(sent[3]==246)
Controls.Wave.click();assert(sent[5]==1000+(246*2201+1100)*101+95)
Controls.Time.slide(.75);assert(sent[5]==1000+(246*2201+1650)*101+95)
Controls.Rise.slide(.5);assert(sent[5]==1000+(125*2201+1650)*101+95)
Controls.Wave.click();assert(sent[5]==95)
local packet=sent[5]
Controls.AllWater.click()
assert(wetMode==2402 and riverMode~=2400 and fresh~=2400 and water~=2400 and style==2402 and sent[5]==packet)
Controls.AllWater.click()
assert(wetMode==2400 and riverMode==2400 and fresh==2400 and water==2400 and style==2400 and sent[5]==packet)
Controls.Close.click();assert(cleared and sent[3]==0 and Controls.Panel.hidden)
"""
if d.luaL_loadstring(L,code.encode()) or d.lua_pcall(L,0,0,0):
 raise RuntimeError(d.lua_tolstring(L,-1,None))
print('Lua UI mock OK')
