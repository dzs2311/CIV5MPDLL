-- Disposable turn-zero SP game with at least six major players.
local id,player=GameInfoTypes,Players[0]
local team=Teams[player:GetTeam()]
local function clear(p)
    return p and not p:IsMountain() and not p:IsWater() and not p:IsImpassable()
        and p:GetFeatureType()~=id.FEATURE_SP_GREAT_RIVER and p:GetOwner()<0 and p:GetNumUnits()==0
end
local home,arms
for n=0,Map.GetNumPlots()-1 do
    local center=Map.GetPlotByIndex(n)
    if center:GetY()>4 and clear(center) then
        local rays={}
        for d=0,5 do
            local p,row=center,{}
            for j=1,3 do
                p=Map.PlotDirection(p:GetX(),p:GetY(),d)
                if not clear(p) then break end
                row[j]=p
            end
            if #row==3 then rays[#rays+1]=row end
        end
        if #rays>=5 then home,arms=center,rays break end
    end
end
assert(home,'need five inland spokes')
team:SetHasTech(id.TECH_SAILING,true,0,false,false)
local function prep(p,river)
    p:SetResourceType(-1,0)
    p:SetFeatureType(river and id.FEATURE_SP_GREAT_RIVER or -1,-1)
    p:SetRevealed(player:GetTeam(),true)
end
prep(home,false)
for i=1,5 do
    local length=i==1 and 2 or 3
    for j=1,length do prep(arms[i][j],j<length) end
end
local city=assert(player:InitCity(home:GetX(),home:GetY()))
local function gold()
    return city:GetYieldRateTimes100(YieldTypes.YIELD_GOLD,false)-city:GetYieldRateTimes100(YieldTypes.YIELD_GOLD,true)
end
local building=id.BUILDING_INLAND_CANAL
city:SetNumRealBuilding(building,1)
local intl=TradeConnectionTypes.TRADE_CONNECTION_INTERNATIONAL
for i=1,5 do
    local p=arms[i][i==1 and 2 or 3]
    local dest=assert(Players[i]:InitCity(p:GetX(),p:GetY()))
    team:Meet(Players[i]:GetTeam(),false)
    local ship=assert(player:InitUnit(id.UNIT_CARGO_SHIP,home:GetX(),home:GetY()))
    assert(ship:CanMakeTradeRouteAt(home,p:GetX(),p:GetY(),intl),'route '..i)
    ship:PushMission(MissionTypes.MISSION_ESTABLISH_TRADE_ROUTE,p:GetPlotIndex(),intl)
    local expected=math.min(i-1,3)
    print('TRADE',i,#player:GetTradeRoutes(),city:GetRiverTradeGold(),gold())
    assert(#player:GetTradeRoutes()==i and city:GetRiverTradeGold()==expected,'cap '..i)
    assert(dest:GetRiverTradeGold()==0,'destination')
end
local before=gold()
city:SetNumRealBuilding(building,0)
print('removed',gold(),before)
assert(city:GetRiverTradeGold()==0 and before-gold()==300,'city total')
city:SetNumRealBuilding(id.BUILDING_DUTCH_GRACHTENGORDEL,1)
assert(city:GetRiverTradeGold()==3,'unique replacement')
print('BONUS passed')
