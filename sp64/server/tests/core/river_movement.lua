-- Disposable standard Continents 30021. For the override profile see river-database.md.
local player=Players[0]
local river=GameInfoTypes.FEATURE_SP_GREAT_RIVER
local a=Map.GetPlot(50,16)
assert(a:GetFeatureType()==river)
local b,bank,dir
for d=0,5 do
    local p=Map.PlotDirection(50,16,d)
    if p:GetFeatureType()==river then b,dir=p,d
    elseif not p:IsWater() and not p:IsMountain() then bank=p end
end
assert(b and bank)
a:SetFeatureType(river,-1,dir)
b:SetFeatureType(river,-1,-1)
for _,p in ipairs({a,b,bank}) do p:SetOwner(0,-1) end
local promo=GameInfoTypes.PROMOTION_INSTA_HEAL
local custom=GameInfo.Units.UNIT_TRIREME.RiverDownstreamCostPercent==25
local ship=player:InitUnit(GameInfoTypes.UNIT_TRIREME,50,16)
local function cost(u,x,y) return y:MovementCost(u,x,600) end
local down,up=cost(ship,a,b),cost(ship,b,a)
print('CHECK downstream='..down..' upstream='..up)
ship:SetHasPromotion(promo,true)
local d2,u2=cost(ship,a,b),cost(ship,b,a)
print('CHECK promoted='..d2..','..u2)
assert(down<up)
if custom then
    assert(d2==u2 and down==math.floor(d2/4) and up==math.floor(u2*1.5))
else
    assert(d2==down and u2==up and up==4*down)
end
ship:SetHasPromotion(promo,false)
assert(cost(ship,a,b)==down and cost(ship,b,a)==up)
ship:Kill(false,-1)
a:SetImprovementType(GameInfoTypes.IMPROVEMENT_SP_FERRY)
local army=player:InitUnit(GameInfoTypes.UNIT_WARRIOR,bank:GetX(),bank:GetY())
local function combat()
    return army:GetMaxAttackStrength(a,bank),army:GetMaxDefenseStrength(bank)
end
local atk,def=combat()
local stop=cost(army,bank,a)
army:SetHasPromotion(promo,true)
local atk2,def2=combat()
local step=cost(army,bank,a)
print('CHECK ferry='..stop..'/'..step..' attack='..atk..'/'..atk2..' defense='..def..'/'..def2)
assert(stop==600 and (step<stop)==custom)
assert((atk2>atk)==custom and (def2>def)==custom)
army:SetHasPromotion(promo,false)
local atk3,def3=combat()
assert(atk3==atk and def3==def and cost(army,bank,a)==stop)
bank:SetRouteType(GameInfoTypes.ROUTE_ROAD)
a:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_TIMBER)
local timber=cost(army,bank,a)
a:SetImprovementType(GameInfoTypes.IMPROVEMENT_SP_BRIDGE)
local stone=cost(army,bank,a)
print('CHECK timber='..timber..' stone='..stone)
assert(stone==math.ceil(timber*(custom and 0.5 or 0.75)))

