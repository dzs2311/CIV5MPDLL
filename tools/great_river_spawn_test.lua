-- check_core.py --setup on a disposable turn-zero Great River game.
local river = assert(GameInfoTypes.FEATURE_SP_GREAT_RIVER)
local player = Players[0]
assert(player:IsHuman() and not player:GetCapitalCity())
for id=0,GameDefines.MAX_CIV_PLAYERS-1 do
    local civ = Players[id]
    if civ and civ:IsAlive() then
        for unit in civ:Units() do
            if unit:GetDomainType()==DomainTypes.DOMAIN_LAND then
                assert(unit:GetPlot():GetFeatureType()~=river, "river start for player "..id)
            end
        end
    end
end
local function open(p)
    return p and not p:IsWater() and not p:IsMountain() and not p:IsImpassable()
        and not p:IsCity() and not p:IsGoody() and p:GetNumUnits()==0
end
local center, ring
for i=0,Map.GetNumPlots()-1 do
    local p = Map.GetPlotByIndex(i)
    if open(p) and p:GetFeatureType()~=river then
        local adjacent = {}
        for d=0,5 do
            local q = Map.PlotDirection(p:GetX(),p:GetY(),d)
            if not open(q) or q:GetArea()~=p:GetArea() then break end
            adjacent[#adjacent+1] = q
        end
        if #adjacent==6 then center,ring=p,adjacent break end
    end
end
player:SetStartingPlot(assert(center))
for i,p in ipairs(ring) do
    p:SetImprovementType(-1)
    p:SetFeatureType(i==6 and -1 or river,-1)
end
local function spawn(kind, expected)
    local result = assert(player:AddFreeUnit(assert(GameInfoTypes[kind])))
    print("CHECK "..kind.." plot="..result:GetPlotIndex().." expected="..expected:GetPlotIndex().." feature="..result:GetFeatureType())
    assert(result:GetPlotIndex()==expected:GetPlotIndex(), "unexpected free unit spawn: "..kind)
end
spawn("UNIT_SCOUT",ring[6])
ring[1]:SetImprovementType(assert(GameInfoTypes.IMPROVEMENT_SP_FERRY))
spawn("UNIT_WORKER",ring[1])
ring[2]:SetImprovementType(assert(GameInfoTypes.IMPROVEMENT_SP_BRIDGE))
spawn("UNIT_WARRIOR",ring[2])
ring[3]:SetImprovementType(assert(GameInfoTypes.IMPROVEMENT_SP_BRIDGE))
ring[3]:SetImprovementPillaged(true)
spawn("UNIT_SCOUT",center)
