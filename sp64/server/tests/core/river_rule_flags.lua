-- Disposable standard Continents seed 30021. Test the same core against two databases.
-- For the alternate DB invert both immunity flags and disable RiverBankBuild on
-- the ten river improvements, and set LandPillageImmune on IMPROVEMENT_FARM.
local player=Players[0]
local team=Teams[player:GetTeam()]
local enemy=Players[1]:GetTeam()
if not team:IsAtWar(enemy) then team:DeclareWar(enemy) end
assert(team:IsAtWar(enemy))
local site=Map.GetPlot(50,16)
assert(site:GetFeatureType()==GameInfoTypes.FEATURE_SP_GREAT_RIVER)
local bank
for d=0,5 do
    local p=Map.PlotDirection(50,16,d)
    if p and not p:IsWater() and not p:IsMountain() and p:GetFeatureType()~=site:GetFeatureType() then bank=p break end
end
assert(bank)
local function enabled(v) return v==1 or v==true end
local normal=enabled(GameInfo.Improvements.IMPROVEMENT_SP_FERRY.RiverBankBuild)
local worker=player:InitUnit(GameInfoTypes.UNIT_WORKER,bank:GetX(),bank:GetY())
site:SetOwner(0,-1)
bank:SetOwner(0,-1)
local names={"SP_FERRY","SPGR_TIMBER","SPGR_STOCKADE","SP_BRIDGE","SPGR_FORT","SPGR_RAIL","SPGR_ARMOUREDRAIL","SPGR_CABLESTAYED","SPGR_BUNKER","SPGR_FISHING"}
for _,key in ipairs(names) do
    local build=GameInfo.Builds["BUILD_"..key]
    local imp=GameInfo.Improvements[build.ImprovementType]
    assert(enabled(imp.RiverBankBuild)==normal and enabled(imp.LandPillageImmune)==normal and enabled(imp.SeaPillageImmune)~=normal,key)
    team:SetHasTech(GameInfoTypes[build.PrereqTech],true,0,false,false)
    assert(player:CanBuild(site,build.ID,0,0,1),"precondition "..key)
    assert(worker:CanBuild(site,build.ID,0,0,1)==normal,"bank "..key)
end
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SP_FERRY)
site:SetImprovementPillaged(true)
assert(worker:CanBuild(site,GameInfoTypes.BUILD_REPAIR,0,0,1)==normal,"repair")
site:SetImprovementPillaged(false)
worker:Kill(false,-1)
site:SetOwner(1,-1)
bank:SetOwner(1,-1)
bank:SetImprovementType(GameInfoTypes.IMPROVEMENT_FARM)
local army=player:InitUnit(GameInfoTypes.UNIT_WARRIOR,bank:GetX(),bank:GetY())
local ship=player:InitUnit(GameInfoTypes.UNIT_TRIREME,50,16)
army:SetMoves(240)
ship:SetMoves(240)
assert(army:CanPillage(bank)==normal,"farm")
for _,key in ipairs(names) do
    site:SetImprovementType(GameInfoTypes["IMPROVEMENT_"..key])
    assert(ship:CanPillage(site)==normal,"sea "..key)
    if key~="SPGR_FISHING" then assert(army:CanPillage(site)~=normal,"land "..key) end
end
print("CHECK river rule flags normal="..tostring(normal).." bank=10 repair=1 land=9 sea=10 farm=1")
