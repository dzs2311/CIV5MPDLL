-- Disposable SP turn-zero game. Compare worked-plot yields, not terrain-specific totals.
local id,player=GameInfoTypes,Players[0]
local team=Teams[player:GetTeam()]
local function tech(k) team:SetHasTech(id[k],true,0,false,false) end
local function open(p)
    return p and p:IsFlatlands() and not p:IsWater() and not p:IsFreshWater()
        and not p:IsCoastalLand() and p:GetNumUnits()==0 and not p:IsCity()
        and p:GetOwner()<0 and p:GetImprovementType()<0 and p:GetFeatureType()<0
end
local function east(p) return Map.PlotDirection(p:GetX(),p:GetY(),DirectionTypes.DIRECTION_EAST) end
local function ne(p) return Map.PlotDirection(p:GetX(),p:GetY(),DirectionTypes.DIRECTION_NORTHEAST) end
local home
for i=0,Map.GetNumPlots()-1 do
    local p=Map.GetPlotByIndex(i)
    if p:GetY()>4 and open(p) and open(east(p)) and open(ne(p)) and open(ne(east(p))) then home=p break end
end
assert(home,'need four clear flat tiles')
local wheel,channel,farm=east(home),ne(home),ne(east(home))
for _,p in ipairs({home,wheel,channel,farm}) do p:SetResourceType(-1,0) end
wheel:SetFeatureType(id.FEATURE_SP_GREAT_RIVER,-1)
local city=assert(player:InitCity(home:GetX(),home:GetY()))
farm:SetOwner(0,city:GetID())
farm:SetImprovementType(id.IMPROVEMENT_FARM)
tech('TECH_ENGINEERING')
local function prod(p) return p:CalculateYield(YieldTypes.YIELD_PRODUCTION,false) end
local function food(p) return p:CalculateYield(YieldTypes.YIELD_FOOD,false) end
local function culture(p) return p:CalculateYield(YieldTypes.YIELD_CULTURE,false) end
local baseFarm=food(farm)
wheel:SetImprovementType(id.IMPROVEMENT_SPGR_WHEEL)
assert(food(farm)==baseFarm+1,'wheel farm')
channel:SetImprovementType(id.IMPROVEMENT_SPGR_AQUEDUCT)
assert(food(farm)==baseFarm+1,'overlap')
local w,c=prod(wheel),prod(channel)
city:SetNumRealBuilding(id.BUILDING_WATERMILL,1)
assert(prod(wheel)==w+1 and prod(channel)==c,'mill only')
city:SetNumRealBuilding(id.BUILDING_AQUEDUCT,1)
assert(prod(wheel)==w+1 and prod(channel)==c+1,'aqueduct only')
player:SetHasPolicy(id.POLICY_FIVE_YEAR_PLAN,true)
assert(prod(wheel)==w+2 and prod(channel)==c+2,'five year plan')
tech('TECH_MACHINERY')
tech('TECH_ELECTRICITY')
tech('TECH_ARCHITECTURE')
tech('TECH_ARCHAEOLOGY')
print('works',w,c,prod(wheel),prod(channel),culture(channel))
assert(prod(wheel)==w+4 and prod(channel)==c+3,'technology')
local wet=prod(channel)
local art=culture(channel)
wheel:SetImprovementPillaged(true)
print('dry',prod(channel),art,culture(channel))
assert(prod(channel)==wet-4 and culture(channel)==art and art>=2,'dry channel')
wheel:SetImprovementPillaged(false)
assert(prod(channel)==wet,'repaired')
print('WORKS passed')
