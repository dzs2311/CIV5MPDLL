-- Destructive fixture for a disposable turn-zero SP Great River map.
-- Use the stage 1 roster with Songhai in slot 2, no pre-existing cities.
local id,player=GameInfoTypes,Players[2]
assert(player:GetCivilizationType()==id.CIVILIZATION_SONGHAI)
local team=Teams[player:GetTeam()]
local river=id.FEATURE_SP_GREAT_RIVER
local function east(p) return Map.PlotDirection(p:GetX(),p:GetY(),DirectionTypes.DIRECTION_EAST) end
local function clean(p)
    return p and p:IsFlatlands() and not p:IsWater() and not p:IsFreshWater()
        and not p:IsCoastalLand() and p:GetNumUnits()==0 and not p:IsCity()
        and p:GetResourceType(-1)<0 and p:GetImprovementType()<0 and p:GetFeatureType()<0
end
local function northeast(p)
    return Map.PlotDirection(p:GetX(),p:GetY(),DirectionTypes.DIRECTION_NORTHEAST)
end
local home
for i=0,Map.GetNumPlots()-1 do
    local p=Map.GetPlotByIndex(i)
    if p:GetY()>4 and clean(p) and clean(east(p)) and clean(east(east(p))) and clean(northeast(p)) then home=p break end
end
assert(home,'need three dry flat plots')
local bank=east(home)
local source=east(bank)
local capital=player:GetStartingPlot()
assert(player:InitCity(capital:GetX(),capital:GetY()))
local city=assert(player:InitCity(home:GetX(),home:GetY()))
team:SetHasTech(id.TECH_THE_WHEEL,true,2,false,false)
team:SetHasTech(id.TECH_ELECTRICITY,true,2,false,false)
Game.FoundPantheon(2,id.BELIEF_MOTHER_RIVER)
local food,gold,faith=YieldTypes.YIELD_FOOD,YieldTypes.YIELD_GOLD,YieldTypes.YIELD_FAITH
local baseGold=home:GetYield(gold)
local function check(tag,along,fresh)
    local mill=city:CanConstruct(id.BUILDING_WATERMILL,0,0,0)
    local hydro=city:CanConstruct(id.BUILDING_HYDRO_PLANT,0,0,0)
    local expected=along and 1 or 0
    assert(hydro==along,tag..' hydro')
    assert(city:CalculateCorruptionScoreFromTrait()==-200*expected,tag..' Songhai')
    assert(city:GetBaseYieldRateFromReligion(food)==expected,tag..' Mother River food')
    assert(city:GetBaseYieldRateFromReligion(faith)==expected,tag..' Mother River faith')
    assert(home:GetYield(gold)==home:CalculateYield(gold,false),tag..' stale gold')
    assert(home:GetYield(gold)==baseGold+expected,tag..' Mother River gold')
    print('CITY '..tag..' river='..tostring(home:IsRiver())..' fresh='..tostring(home:IsFreshWater()))
    assert(home:IsRiver()==along and home:IsRiverSide()==along,tag..' river')
    assert(home:IsFreshWater()==fresh and mill==along,tag..' water or mill')
    assert(not city:IsCoastal(20),tag..' inland')
end
check('dry',false,false)
source:SetFeatureType(river,-1)
source:SetImprovementType(id.IMPROVEMENT_SPGR_WHEEL)
bank:SetImprovementType(id.IMPROVEMENT_SPGR_AQUEDUCT)
check('channel',false,true)
source:SetImprovementPillaged(true)
check('cut',false,false)
source:SetImprovementPillaged(false)
check('repaired',false,true)
bank:SetImprovementType(-1)
source:SetImprovementType(-1)
source:SetFeatureType(-1,-1)
bank:SetFeatureType(river,-1)
check('great',true,true)
local field=northeast(home)
assert(field:IsRiver())
local function bonus(key,y)
    local before=field:CalculateYield(y,false)
    city:SetNumRealBuilding(id[key],1)
    local delta=field:CalculateYield(y,false)-before
    assert(delta==1,key..' bonus '..delta)
    city:SetNumRealBuilding(id[key],0)
    assert(field:CalculateYield(y,false)==before,key..' removal')
end
bonus('BUILDING_TB_WONDER_BUILDER',gold)
bonus('BUILDING_BABYLON_WATER_PUMP',food)
bonus('BUILDING_INLAND_CANAL',YieldTypes.YIELD_PRODUCTION)
home:SetWOfRiver(true,FlowDirectionTypes.FLOWDIRECTION_NORTH)
check('both',true,true)
bank:SetFeatureType(-1,-1)
check('ordinary',true,true)
home:SetWOfRiver(false,FlowDirectionTypes.NO_FLOWDIRECTION)
check('removed',false,false)
-- Exercise loss of the last great river without a thin river remaining.
bank:SetFeatureType(river,-1)
check('restored great',true,true)
bank:SetFeatureType(-1,-1)
check('last great removed',false,false)
-- Found a city next to a pre-existing single-tile river mouth.
-- Only the mouth touches the sea. Closing it must revoke port eligibility.
local town,mouth
for i=0,Map.GetNumPlots()-1 do
    local p=Map.GetPlotByIndex(i)
    if clean(p) and p:GetOwner()<0 and p:GetY()>4 then
        for dir=0,5 do
            local q=Map.PlotDirection(p:GetX(),p:GetY(),dir)
            if q and not q:IsWater() and not q:IsMountain() and q:IsCoastalLand(20)
                and q:GetFeatureType()<0 and q:GetImprovementType()<0 and q:GetNumUnits()==0
                and q:GetOwner()<0 and q:GetResourceType(-1)<0 then
                town,mouth=p,q
                break
            end
        end
    end
    if town then break end
end
assert(town,'need a clear inland site one tile from the sea')
mouth:SetFeatureType(river,-1)
local port=assert(player:InitCity(town:GetX(),town:GetY()))
assert(port:IsCoastal(20) and town:IsRiver() and town:IsFreshWater(),'river port')
assert(port:CanConstruct(id.BUILDING_WATERMILL,0,0,0),'river mill')
mouth:SetFeatureType(-1,-1)
assert(not port:IsCoastal(20) and not town:IsRiver(),'closed mouth')
mouth:SetFeatureType(river,-1)
assert(port:IsCoastal(20) and town:IsRiver(),'reopened mouth')
print('CITY passed')
