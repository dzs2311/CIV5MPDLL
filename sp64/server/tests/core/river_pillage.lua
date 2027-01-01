-- Disposable --check on a fresh Great River map, e.g. standard Continents 30021.
local player=Players[0]
local team=Teams[player:GetTeam()]
local enemy=Players[1]:GetTeam()
if not team:IsAtWar(enemy) then team:DeclareWar(enemy) end
assert(team:IsAtWar(enemy))
local site,bank
for i=0,Map.GetNumPlots()-1 do
    local p=Map.GetPlotByIndex(i)
    if p:GetFeatureType()==GameInfoTypes.FEATURE_SP_GREAT_RIVER and p:GetNumUnits()==0 then
        for d=0,5 do
            local q=Map.PlotDirection(p:GetX(),p:GetY(),d)
            if q and not q:IsWater() and not q:IsMountain() and q:GetFeatureType()~=p:GetFeatureType() and q:GetNumUnits()==0 then
                site,bank=p,q
                break
            end
        end
    end
    if site then break end
end
assert(site)
site:SetOwner(1,-1)
bank:SetOwner(1,-1)
bank:SetImprovementType(GameInfoTypes.IMPROVEMENT_FARM)
local function spawn(kind,p)
    local u=player:InitUnit(GameInfoTypes[kind],p:GetX(),p:GetY())
    assert(u and u:GetPlot()==p,kind)
    u:SetMoves(240)
    return u
end
local army=spawn("UNIT_WARRIOR",bank)
assert(army:CanPillage(bank),"ordinary farm")
local ship=spawn("UNIT_TRIREME",site)
local names={"SP_FERRY","SPGR_TIMBER","SPGR_STOCKADE","SP_BRIDGE","SPGR_FORT","SPGR_RAIL","SPGR_ARMOUREDRAIL","SPGR_CABLESTAYED","SPGR_BUNKER","SPGR_FISHING"}
for _,key in ipairs(names) do
    site:SetImprovementType(assert(GameInfoTypes["IMPROVEMENT_"..key]))
    assert(ship:CanPillage(site),"ship "..key)
    assert(not army:CanPillage(site),"army "..key)
end
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_TIMBER)
local guard=spawn("UNIT_WARRIOR",site)
guard:PushMission(MissionTypes.MISSION_PILLAGE)
assert(not site:IsImprovementPillaged() and guard:GetPlot()==site,"bridge guard")
guard:Kill(false,-1)
ship:PushMission(MissionTypes.MISSION_PILLAGE)
assert(site:IsImprovementPillaged(),"naval mission")
assert(not ship:CanPillage(site),"repeat")
print("CHECK river pillage: 10 land denials, 10 naval permissions, farm and bridge missions passed")
