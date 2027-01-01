from pathlib import Path
import ctypes as c
import sys
dll=c.CDLL(str(Path(sys.argv[1]).resolve()))
dll.luaL_newstate.restype=c.c_void_p
L=c.c_void_p(dll.luaL_newstate())
dll.luaL_openlibs(L)
dll.lua_tolstring.restype=c.c_char_p
def check(code):
 if code: raise RuntimeError(dll.lua_tolstring(L,-1,None))
root=next((Path(__file__).resolve().parents[1].parent/'SuperPower').glob('Super*/UI/InGame/WorldView'))
u=(root/'UnitPanel.lua').read_text(encoding='utf-8-sig')
v=root.with_suffix('.lua').read_text(encoding='utf-8-sig')
import xml.etree.ElementTree as ET
assert ET.parse(root/'UnitPanel.xml').find(".//*[@ID='RiverSiteButton']") is not None
for name in ('PlotHelpManager.lua','UnitList.lua'):
 check(dll.luaL_loadstring(L,(root.parent/name).read_text(encoding='utf-8-sig').encode()))
for x in (u,v,(root.parent/'PlotMouseoverInclude.lua').read_text(encoding='utf-8-sig'),(root.parent/'TopPanel.lua').read_text(encoding='utf-8-sig')):check(dll.luaL_loadstring(L,x.encode()))
# A replacement layout may omit the optional locate button. Exercise both
# registration and the remote progress update with and without the overlay.
locate=u[u.index('local function LocateRiverSite()'):u.index('function OnUnitRClicked()')]
hide=u[u.index('if Controls.RiverSiteButton then Controls.RiverSiteButton:SetHide(true)'):u.index('local buildType = unit:GetBuildType();',u.index('if Controls.RiverSiteButton then Controls.RiverSiteButton:SetHide(true)'))]
progress=u[u.index('local coords = " (" .. site:GetX()'):u.index('local total = math.max(1, site:GetBuildTurnsTotal')].rsplit('else',1)[0]
for present in ('true','false'):
 code='''
local present='''+present+'''
local click,hidden,tip,focused
local button={RegisterCallback=function(_,_,f)click=f end,SetHide=function(_,v)hidden=v end,SetToolTipString=function(_,v)tip=v end}
local Controls={RiverSiteButton=present and button or nil}
local Mouse={eLClick=1}
local site={GetX=function()return 45 end,GetY=function()return 58 end}
local unit={GetOwner=function()return 0 end, GetBuildType=function(_,arg)return arg and 9 or 1 end,
 GetPlot=function()return {GetPlotIndex=function()return 8 end}end}
local UI={GetHeadSelectedUnit=function()return unit end,LookAt=function(t)focused=t end}
local Game={GetActivePlayer=function()return 0 end}
local Map={GetPlotByIndex=function(i)assert(i==9) return site end}
local Locale={ConvertTextKey=function(k)return k end}
local civilianUnitStr="50%"
'''+locate+hide+progress+'''
if present then
 assert(hidden==false and tip:find("45, 58"))
 click() assert(focused==site)
else
 assert(not click and civilianUnitStr=="50% (45, 58)")
end
'''
 check(dll.luaL_loadstring(L,code.encode()))
 check(dll.lua_pcall(L,0,0,0))
s='''
local marks, edges={}, {}
function Vector4(r,g,b,a)return g end
function Vector2(x,y)return x end
function ToHexFromGrid(x)return x end
GenericWorldAnchorTypes={WORLD_ANCHOR_WORKER=7}
local function event()return {Add=function(f) end}end
Events={LoadScreenClose={Add=function(f)loaded=f end},SerialEventHexHighlight=function(x,on,c,style)assert(style=="GUHB") edges[x]=on and c or nil end,ActivePlayerTurnEnd=event(),GameplaySetActivePlayer=event(),UnitSelectionChanged=event(),GenericWorldAnchor=function(kind,on,x,y,build)
assert(kind==7)
if on then assert(not marks[x]) marks[x]=build else assert(marks[x]==build) marks[x]=nil end end}
LuaEvents={SPGRSiteHelp=function(lines)siteHelp=lines end,SPGRChooseBuild={Add=function(f)choose=f end},SPGRStopBuildSelection=event()}
GameInfo={Builds={[5]={ID=5,ImprovementType='bridge'},[6]={ID=6,Repair=true}},Improvements={bridge={RiverBankBuild=1}}}
GameInfoTypes={FEATURE_SP_GREAT_RIVER=4}
ActionSubTypes={ACTIONSUBTYPE_BUILD=1}
MissionTypes={MISSION_BUILD=8}
GameMessageTypes={GAMEMESSAGE_PUSH_MISSION=1}
MouseEvents={LButtonUp=1,RButtonUp=2,LButtonDown=3,RButtonDown=4}
KeyEvents={KeyDown=5} Keys={VK_ESCAPE=27}

local function tile(id,f)return {GetOwner=function()return 2 end,IsVisible=function()return true end,GetX=function()return id end,GetY=function()return 0 end,GetFeatureType=function()return f end,IsWater=function()return false end,GetPlotIndex=function()return id end}end
local p={[0]=tile(0,4),[1]=tile(1,4),[2]=tile(2,-1)}
local enabled={[0]=true}
local unit={GetOwner=function()return 2 end,GetPlot=function()return p[2]end,GetID=function()return 9 end,MovesLeft=function()return 2 end,CanBuild=function(self,t,b,v,g,r)return enabled[t:GetPlotIndex()] and (t==p[2] or r==1) end}
UI={GetHeadSelectedUnit=function()return unit end,GetMouseOverHex=function()return 1 end}
Map={GetPlotByIndex=function(i)return p[i]end,GetPlot=function(i)return p[i]end,PlotDirection=function(x,y,d)if d<2 then return p[d]end end}
local sent={}
Game={GetActiveTeam=function()return 2 end,GetActivePlayer=function()return 2 end,SelectionListGameNetMessage=function(m,a,b,t)sent[#sent+1]=t end}
'''+u[u.index('local function RiverBuildTargets'):u.index('function UpdateUnitActions(unit)')]+u[u.index('local function RiverBlockedReason'):u.index('function OnUnitActionClicked(action)')]+v[v.index('local riverOrder'):v.index('ContextPtr:SetInputHandler( InputHandler')]+'''
local function run(id)choose(id,RiverBuildTargets(unit,{SubType=1,MissionData=id}))end
run(5) assert(marks[0]==5 and edges[0]==0.02 and #sent==0)
InputHandler(1) assert(marks[0]==5 and #sent==0)
UI.GetMouseOverHex=function()return 0 end
InputHandler(1) assert(not next(marks) and not next(edges)) assert(sent[1]==1073741824)
UI.GetMouseOverHex=function()return 1 end
enabled[1]=true run(5) assert(marks[0]==5 and marks[1]==5 and edges[0]==0.02 and edges[1]==1) UI.GetMouseOverHex=function()return 0 end HoverRiverSite() assert(edges[0]==1 and edges[1]==0.02) UI.GetMouseOverHex=function()return 1 end HoverRiverSite() assert(#sent==1)
InputHandler(2) assert(not next(marks) and not next(edges)) assert(#sent==1)
run(5) InputHandler(1) assert(sent[2]==1073741825)
run(5) enabled[1]=false InputHandler(1) assert(#sent==2)
enabled[2]=true run(6) SendRiverBuild(p[2]) assert(sent[3]==-1)
run(6) InputHandler(5,27) assert(not riverOrder and not next(marks) and not next(edges))
local calls=0
unit.GetBuildType=function()return 5 end
unit.RefreshBankWorkAnimation=function() calls=calls+1 end
GameDefines={MAX_CIV_PLAYERS=3}
Players={[2]={IsAlive=function()return true end,Units=function()
 local list={unit,{GetBuildType=function()return -1 end,RefreshBankWorkAnimation=error},{}}
 local n=0
 return function() n=n+1 return list[n] end
end}}
run(5) loaded() loaded() assert(calls==0 and #sent==3 and not riverOrder and not next(marks) and not next(edges))
Locale={ConvertTextKey=function(k,value)return value and k..value or k end}
local site=p[0]
local build=GameInfo.Builds[5]
build.Type='BUILD_TEST'
GameInfo.Improvements.bridge.Description="Bridge"
GameInfo.Improvements.bridge.GoldMaintenance=2
site.GetRevealedImprovementType=function()return -1 end
site.GetBuildProgress=function()return 0 end
site.GetBuildTurnsLeft=function(self,id,owner,now,later)assert(id==5 and owner==2 and now==200 and later==100) return 4 end
site.GetRiverBuildPreview=function(self,id,estimate)if estimate then return nil,350 else return "TXT_KEY_SPGR_SPACING" end end
unit.GetBuildType=function()return -1 end
unit.WorkRate=function()return 100 end
local text=RiverSiteLine(unit,site,build,false)
assert(text:find("Bridge") and text:find("NUM_TURNS5") and text:find("1.5%[ICON_GOLD%]"))
choose(5,{0},{[0]=text}) assert(siteHelp[0]==text)
InputHandler(2) assert(siteHelp==nil)
for i=0,1 do p[i].GetNumUnits=function()return 0 end end
assert(RiverSiteLine(unit,site,build,true):find("TXT_KEY_SPGR_SPACING"))
enabled[0]=false
unit.GetUnitType=function()return 1 end
GameInfo.Units={[1]={Type="UNIT_WORKER"}}
GameInfo.Unit_Builds=function(filter)
 assert(filter.UnitType=="UNIT_WORKER")
 local done=false
 return function()if not done then done=true return {BuildType=build.Type} end end
end
local legal,blocked=RiverBuildTargets(unit,{SubType=1,MissionData=5})
assert(legal==nil and #blocked==2)
build.PrereqTech="TECH_TEST"
GameInfo.Technologies={TECH_TEST={ID=3,Description="TestTech"}}
Teams={[2]={GetTeamTechs=function()return {HasTech=function()return false end} end}}
assert(RiverSiteLine(unit,site,build,true):find("TestTech"))
-- Engine visibility alone must not expose future builds. Test action 0 too.
GameInfoActions={}
local unlocked=0
Teams[2].GetTeamTechs=function()return {HasTech=function(_,id)return id<=unlocked end} end
for i=0,8 do
 local tier=math.floor((i+1)/2)
 local tech="TECH_"..tier
 GameInfo.Technologies[tech]={ID=tier}
 GameInfoActions[i]={Visible=true,SubType=1,MissionData=10+i}
 GameInfo.Builds[10+i]={ID=10+i,Type="B"..i,ImprovementType="bridge",PrereqTech=tech,
  BuildGroup=i==0 and "ferry" or i%2==1 and "civil" or "military",BuildGroupPriority=tier}
end
GameInfo.Unit_Builds=function()
 local i=-1
 return function()i=i+1 if i<=8 then return {BuildType="B"..i} end end
end
local function yes()return true end
for tier=0,4 do
 unlocked=tier
 local choices=BuildChoices(unit,yes,yes,{})
 for i=0,8 do
  assert((not not choices[i])==(i==0 or i==2*tier or i==2*tier-1))
  if choices[i] then assert(not choices[i].enabled and #choices[i].blocked==2) end
 end
end
unit.CanBuild=function(_,t,id)return (t==p[0] and id==17) or (t==p[1] and id==13) end
Game.CanHandleAction=yes
local sites,invalid,byPlot=ActionSites(unit,7)
assert(#sites==2 and #invalid==0 and byPlot[0]==17 and byPlot[1]==13)
assert(select(4,ActionSites(unit,3)))
local command
Game.SelectionListGameNetMessage=function(_,_,id,t)command=id assert(t==1073741825) end
choose(17,sites,{},byPlot)
assert(marks[0]==17 and marks[1]==13)
SendRiverBuild(p[1])
assert(command==13 and not next(marks))
'''
check(dll.luaL_loadstring(L,s.encode()))
check(dll.lua_pcall(L,0,0,0))
# Replay with a clean UI context. Target IDs and cancellation must agree.
check(dll.luaL_loadstring(L,s.encode()))
check(dll.lua_pcall(L,0,0,0))
print('Bank mission selection and replay passed')
