-- Headless test only, on a disposable copy of IGE1 with no save-out.
-- This changes the active team's tech and creates units in memory.
local id=Game.GetActivePlayer()
print("TEST active",id)
if not Players[id] then id=0 end
local pl=Players[id]
local team=Teams[pl:GetTeam()]
for _,xy in ipairs({{110,61},{111,61},{89,46},{89,45},{113,59},{66,18}}) do
 local p=Map.GetPlot(xy[1],xy[2])
 print("PLOT",xy[1],xy[2],p:GetPlotType(),p:GetFeatureType(),p:GetImprovementType(),p:IsRiverSide())
end
local from=Map.GetPlot(89,45)
local target=Map.GetPlot(89,46)
local nextRiver=Map.GetPlot(90,46)
local function check()
 local land=pl:InitUnit(GameInfoTypes.UNIT_WARRIOR,89,45)
 print("TEST land",team:CanEmbark(),land:CanMoveThrough(target),land:CanEmbarkOnto(from,target,false),land:IsEmbarked())
 return land
end
assert(target:GetFeatureType()==GameInfoTypes.FEATURE_SP_GREAT_RIVER)
assert(nextRiver:GetFeatureType()==GameInfoTypes.FEATURE_SP_GREAT_RIVER)
assert(not team:CanEmbark())
local old=check()
local function go(u,x,y)
 u:SetMoves(240)
 u:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
 print("MOVE",x,y,"actual",u:GetX(),u:GetY(),u:IsEmbarked())
end
go(old,89,46)
assert(old:GetX()==89 and old:GetY()==45 and not old:IsEmbarked())
old:Kill(false,-1)
team:SetHasTech(GameInfoTypes.TECH_OPTICS,true,id,false,false)
local u=check()
go(u,89,46)
assert(u:GetX()==89 and u:GetY()==46 and u:IsEmbarked())
go(u,90,46)
assert(u:GetX()==90 and u:GetY()==46 and u:IsEmbarked())
go(u,89,45)
assert(u:GetX()==89 and u:GetY()==45 and not u:IsEmbarked())
local sea=pl:InitUnit(GameInfoTypes.UNIT_TRIREME,90,46)
print("TEST ship",sea:CanMoveThrough(target))
go(sea,89,46)
assert(sea:GetX()==89 and sea:GetY()==46 and not sea:IsEmbarked())
