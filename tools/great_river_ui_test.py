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
for x in (u,v,(root.parent/'PlotMouseoverInclude.lua').read_text(encoding='utf-8-sig'),(root.parent/'TopPanel.lua').read_text(encoding='utf-8-sig')):check(dll.luaL_loadstring(L,x.encode()))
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
LuaEvents={SPGRChooseBuild={Add=function(f)choose=f end},SPGRStopBuildSelection=event()}
GameInfo={Builds={[5]={ID=5,ImprovementType='bridge'},[6]={ID=6,Repair=true}},Improvements={bridge={RiverBankBuild=1}}}
GameInfoTypes={FEATURE_SP_GREAT_RIVER=4}
ActionSubTypes={ACTIONSUBTYPE_BUILD=1}
MissionTypes={MISSION_BUILD=8}
GameMessageTypes={GAMEMESSAGE_PUSH_MISSION=1}
MouseEvents={LButtonUp=1,RButtonUp=2,LButtonDown=3,RButtonDown=4}
KeyEvents={KeyDown=5} Keys={VK_ESCAPE=27}

local function tile(id,f)return {GetX=function()return id end,GetY=function()return 0 end,GetFeatureType=function()return f end,IsWater=function()return false end,GetPlotIndex=function()return id end}end
local p={[0]=tile(0,4),[1]=tile(1,4),[2]=tile(2,-1)}
local enabled={[0]=true}
local unit={GetOwner=function()return 2 end,GetPlot=function()return p[2]end,GetID=function()return 9 end,MovesLeft=function()return 2 end,CanBuild=function(self,t,b,v,g,r)return enabled[t:GetPlotIndex()] and (t==p[2] or r==1) end}
UI={GetHeadSelectedUnit=function()return unit end,GetMouseOverHex=function()return 1 end}
Map={GetPlotByIndex=function(i)return p[i]end,GetPlot=function(i)return p[i]end,PlotDirection=function(x,y,d)if d<2 then return p[d]end end}
local sent={}
Game={GetActivePlayer=function()return 2 end,SelectionListGameNetMessage=function(m,a,b,t)sent[#sent+1]=t end}
'''+u[u.index('local function RiverBuildTargets'):u.index('function UpdateUnitActions(unit)')]+v[v.index('local riverOrder'):v.index('ContextPtr:SetInputHandler( InputHandler')]+'''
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
run(5) loaded() assert(calls==1 and #sent==3 and not riverOrder and not next(marks) and not next(edges))
'''
check(dll.luaL_loadstring(L,s.encode()))
check(dll.lua_pcall(L,0,0,0))
# Replay with a clean UI context. Target IDs and cancellation must agree.
check(dll.luaL_loadstring(L,s.encode()))
check(dll.lua_pcall(L,0,0,0))
print('Bank mission selection and replay passed')
