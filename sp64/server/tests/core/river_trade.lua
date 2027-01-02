-- Run as --lua-probe on a disposable SP Continents map with --turns 1
-- and --lua-test river_trade_cut.lua. Arm autoplay before founding a human city.
Game.SetAIAutoPlay(2,0)
-- Disposable SP Continents game, turn zero, Great River enabled.
local id,owner,other=GameInfoTypes,Players[0],Players[1]
local team=Teams[owner:GetTeam()]
local river=id.FEATURE_SP_GREAT_RIVER
local line
for i=0,Map.GetNumPlots()-1 do
    local p=Map.GetPlotByIndex(i)
    local row={}
    for j=1,7 do
        if not p or p:GetY()<5 or p:IsWater() or p:IsMountain() or p:IsImpassable()
            or p:IsRiver() or p:IsCoastalLand() or p:GetFeatureType()==river or p:GetNumUnits()>0
            or p:GetOwner()>=0 or p:GetImprovementType()>=0 then break end
        row[j]=p
        p=Map.PlotDirection(p:GetX(),p:GetY(),DirectionTypes.DIRECTION_EAST)
    end
    if #row==7 then line=row break end
end
assert(line,'need inland corridor')
local a,b=line[1],line[7]
for _,p in ipairs(line) do
    p:SetFeatureType(-1,-1)
    p:SetResourceType(-1,0)
    p:SetRevealed(owner:GetTeam(),true)
end
local city=assert(owner:InitCity(a:GetX(),a:GetY()))
local dest=assert(other:InitCity(b:GetX(),b:GetY()))
team:Meet(other:GetTeam(),false)
local function cargo() return city:CanTrain(id.UNIT_CARGO_SHIP,0,0) end
team:SetHasTech(id.TECH_POTTERY,true,0,false,false)
assert(not cargo(),'dry city')
for j=2,6 do line[j]:SetFeatureType(river,-1) end
assert(not cargo(),'missing sailing')
team:SetHasTech(id.TECH_SAILING,true,0,false,false)
assert(cargo() and not city:IsCoastal(0) and not dest:IsCoastal(0),'inland cargo only')
local ship=assert(owner:InitUnit(id.UNIT_CARGO_SHIP,a:GetX(),a:GetY()))
local intl=TradeConnectionTypes.TRADE_CONNECTION_INTERNATIONAL
local function route() return ship:CanMakeTradeRouteAt(a,b:GetX(),b:GetY(),intl) end
assert(route(),'continuous great river')
line[4]:SetFeatureType(-1,-1)
assert(not route(),'disconnected river')
line[4]:SetImprovementType(id.IMPROVEMENT_SPGR_AQUEDUCT)
assert(not route(),'aqueduct cannot carry cargo')
line[4]:SetImprovementType(id.IMPROVEMENT_SPGR_CANAL)
assert(route(),'connected canal')
local function canalGold()
    return line[4]:CalculateImprovementYieldChange(id.IMPROVEMENT_SPGR_CANAL,YieldTypes.YIELD_GOLD,0)
end
assert(canalGold()==1,'open canal base gold')
line[4]:SetImprovementPillaged(true)
assert(not route() and canalGold()==0,'pillaged canal')
line[4]:SetImprovementPillaged(false)
assert(route(),'repaired canal')
local f=line[2]
local function yieldAt(y) return f:CalculateYield(y,false) end
local food,prod,gold=YieldTypes.YIELD_FOOD,YieldTypes.YIELD_PRODUCTION,YieldTypes.YIELD_GOLD
local initial=yieldAt(food)
f:SetImprovementType(id.IMPROVEMENT_SPGR_FISHING)
assert(yieldAt(food)==initial+2,'fishing base')
team:SetHasTech(id.TECH_FISHERY,true,0,false,false)
assert(yieldAt(food)==initial+3,'fishery')
local beforeCompass=yieldAt(gold)
team:SetHasTech(id.TECH_COMPASS,true,0,false,false)
assert(yieldAt(gold)==beforeCompass+1,'compass')
team:SetHasTech(id.TECH_FERTILIZER,true,0,false,false)
assert(yieldAt(food)==initial+4,'fertilizer')
team:SetHasTech(id.TECH_GENETIC_ENGEERING,true,0,false,false)
assert(yieldAt(food)==initial+5,'genetic engineering')
local beforeMill=yieldAt(prod)
city:SetNumRealBuilding(id.BUILDING_WATERMILL,1)
assert(yieldAt(prod)==beforeMill+1,'water mill')
local cash=yieldAt(gold)
city:SetNumRealBuilding(id.BUILDING_SEAPORT,1)
assert(yieldAt(gold)==cash+1,'seaport')
city:SetNumRealBuilding(id.BUILDING_SEAPORT,0)
local industry=yieldAt(prod)
owner:SetHasPolicy(id.POLICY_MARITIME_INFRASTRUCTURE,true)
assert(yieldAt(prod)==industry+1,'maritime')
owner:SetHasPolicy(id.POLICY_FIVE_YEAR_PLAN,true)
assert(yieldAt(prod)==industry+1,'non-stacking')
owner:SetHasPolicy(id.POLICY_MARITIME_INFRASTRUCTURE,false)
assert(yieldAt(prod)==industry+1,'five year plan')
assert(yieldAt(prod)==beforeMill+2 and yieldAt(gold)==beforeCompass+1,'inland fishing')
print('FISH inland',yieldAt(food),yieldAt(prod),yieldAt(gold))
city:SetNumRealBuilding(id.BUILDING_SEAPORT,1)
assert(yieldAt(gold)==beforeCompass+2,'compass and seaport')
print('FISH port',yieldAt(food),yieldAt(prod),yieldAt(gold))
city:SetNumRealBuilding(id.BUILDING_SEAPORT,0)
city:SetNumRealBuilding(id.BUILDING_WATERMILL,0)
assert(yieldAt(prod)==beforeMill+1,'mill removed')
team:SetHasTech(id.TECH_STEAM_POWER,true,0,false,false)
assert(canalGold()==2,'steam power')
assert(route(),'fishing keeps river open')
city:SetNumRealBuilding(id.BUILDING_INLAND_CANAL,1)
assert(city:GetRiverTradeGold()==0,'preview must not pay')
ship:PushMission(MissionTypes.MISSION_ESTABLISH_TRADE_ROUTE,b:GetPlotIndex(),intl)
local routes=owner:GetTradeRoutes()
assert(#routes==1 and routes[1].Domain==DomainTypes.DOMAIN_SEA,'active cargo')
assert(city:GetRiverTradeGold()==1,'mixed river/canal pays once')
owner:GetTradeRoutesAvailable()
assert(city:GetRiverTradeGold()==1,'refresh must not pay again')
local second=owner:InitUnit(id.UNIT_CARGO_SHIP,a:GetX(),a:GetY())
assert(not second:CanMakeTradeRouteAt(a,b:GetX(),b:GetY(),intl),'duplicate')
line[4]:SetImprovementPillaged(true)
assert(city:GetRiverTradeGold()==0,'broken route still pays')
print('TRADE setup passed')
