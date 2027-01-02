-- Disposable turn-zero Great River game. Optional custom test: timber road 7,
-- cap 5, percent 75, defense 40 and bank 17. Leave the ferry as a baseline.
local player=Players[0]
local river=GameInfoTypes.FEATURE_SP_GREAT_RIVER
local function land(p)
    return p and not p:IsMountain() and not p:IsWater() and p:GetFeatureType()~=river
        and not p:IsCity() and p:GetNumUnits()==0 and p:GetRouteType()<0
end
local site,a,b
for i=0,Map.GetNumPlots()-1 do
    local p=Map.GetPlotByIndex(i)
    if p:GetFeatureType()==river and p:GetImprovementType()<0 and p:GetNumUnits()==0 then
        for d=0,2 do
            local left=Map.PlotDirection(p:GetX(),p:GetY(),d)
            local right=Map.PlotDirection(p:GetX(),p:GetY(),d+3)
            if land(left) and land(right) then site,a,b=p,left,right break end
        end
    end
    if site then break end
end
if not site then
    -- Headless checks may run a map without the Great River generator. Use a
    -- synthetic three-plot crossing on ordinary land.
    for i=0,Map.GetNumPlots()-1 do
        local p=Map.GetPlotByIndex(i)
        if land(p) then
            for d=0,2 do
                local left=Map.PlotDirection(p:GetX(),p:GetY(),d)
                local right=Map.PlotDirection(p:GetX(),p:GetY(),d+3)
                if land(left) and land(right) then
                    p:SetFeatureType(river,-1)
                    site,a,b=p,left,right
                    break
                end
            end
        end
        if site then break end
    end
end
assert(site)
for _,p in ipairs({site,a,b}) do p:SetOwner(0,-1) end
-- SetOwner alone does not rebuild the player's owned plot list.
local start=player:GetStartingPlot()
assert(player:InitCity(start:GetX(),start:GetY()))
local function income()
    local _,v=player:GetCityConnectionGoldTimes100(true)
    return assert(v)
end
local u=player:InitUnit(GameInfoTypes.UNIT_WARRIOR,a:GetX(),a:GetY())
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SP_FERRY)
local base=u:GetMaxDefenseStrength(site)
local bank=u:GetMaxDefenseStrength(a)
local initial=income()
local road=GameInfoTypes.ROUTE_ROAD
a:SetRouteType(road)
b:SetRouteType(road)
assert(income()==initial,"no ferry road income")
local custom=GameInfo.Improvements.IMPROVEMENT_SPGR_TIMBER.RiverRoadGold==7
local function check(key,gold,fortified)
    site:SetImprovementType(GameInfoTypes["IMPROVEMENT_"..key])
    local guard=player:InitUnit(GameInfoTypes.UNIT_WARRIOR,site:GetX(),site:GetY())
    assert(guard:GetPlot()==site)
    local delta=income()-initial
    local span=u:GetMaxDefenseStrength(site)
    local shore=u:GetMaxDefenseStrength(a)
    print("CHECK "..key.." gold100="..delta.." defense="..span.."/"..base.." bank="..shore.."/"..bank)
    assert(delta==gold,"toll "..key.." "..delta)
    assert((span>base)==fortified and (shore>bank)==fortified,"defense "..key)
    guard:Kill(false,-1)
end
check("SPGR_TIMBER",custom and 375 or 100,custom)
check("SPGR_STOCKADE",50,true)
site:SetImprovementPillaged(true)
assert(income()==initial and u:GetMaxDefenseStrength(a)==bank,"pillaged crossing")
print("CHECK river economics passed")
