-- P5headless standard.json, Continents 30021/40021, --steps 0 --check
local id=GameInfoTypes
local player=Players[0]
local team=Teams[player:GetTeam()]
local c=player:InitCity(50,14)
local east=player:InitCity(52,18)
local closed=player:InitCity(20,26)
local coast=player:InitCity(30,4)
for _,k in ipairs({"AGRICULTURE","THE_WHEEL","FISHERY","SAILING","OPTICS","COMPASS"}) do team:SetHasTech(id["TECH_"..k],true,0,false,false) end
player:ChangeNumResourceTotal(id.RESOURCE_MANPOWER,30)
player:ChangeNumResourceTotal(id.RESOURCE_CONSUMER,30)
player:ChangeGold(10000)
player:ChangeFaith(10000)
for _,q in ipairs({c,closed,coast,east}) do
 for _,k in ipairs({"WOOD_DOCK","LIGHTHOUSE","GRANARY"}) do q:SetNumRealBuilding(id["BUILDING_"..k],1) end
end
local u=id.UNIT_NAVAL_MILITIA
local gold,faith=YieldTypes.YIELD_GOLD,YieldTypes.YIELD_FAITH
local function buy(q,y) return q:IsCanPurchase(true,true,u,-1,-1,y) end

for x=47,54 do for y=13,21 do Map.GetPlot(x,y):SetRevealed(player:GetTeam(),true) end end
local berth=Map.GetPlot(50,15)
local function count(t)
 local n=0
 for i=0,t:GetNumUnits()-1 do if t:GetUnit(i):GetUnitType()==u then n=n+1 end end
 return n
end
assert(buy(c,gold) and buy(coast,gold) and not buy(closed,gold))
assert(buy(c,faith)==buy(coast,faith))
coast:Purchase(u,-1,-1,gold)
assert(count(coast:Plot())==1,"ordinary coastal purchase moved")
assert(c:CanTrain(id.UNIT_CARGO_SHIP,0,0),"cargo ship eligibility")
assert(c:CanTrain(u,0,0) and not closed:CanTrain(u,0,0))
for i=1,2 do player:InitUnit(u,50,14) end
assert(count(c:Plot())==2 and count(berth)==0)
c:PushOrder(OrderTypes.ORDER_TRAIN,u,-1,0,true,false)
assert(c:GetOrderQueueLength()==1)
c:SetUnitProduction(u,c:GetProductionNeeded())
local progress=c:GetUnitProduction(u)
assert(buy(c,gold),"expected free channel")
berth:SetOwner(1,-1,true,true)
assert(not buy(c,gold),"foreign berth accepted")
berth:SetOwner(0,c:GetID(),true,true)
local blockers={}
local cap=berth:GetUnitLimit()
print("CHECK cap="..cap)
for i=1,cap do blockers[i]=player:InitUnit(u,50,15) end
local wallet=player:GetGold()
print("CHECK full="..tostring(not buy(c,gold)).." train="..tostring(c:CanTrain(u,0,0)))
assert(not buy(c,gold) and not buy(c,faith) and c:CanTrain(u,1,0))
c:Purchase(u,-1,-1,gold)
assert(wallet==player:GetGold())
c:PopOrder(0,1,0)
assert(c:GetOrderQueueLength()==1 and count(c:Plot())==2 and count(berth)==cap,"blocked order lost")
assert(c:GetUnitProduction(u)==progress,"progress lost")
for _,unit in ipairs(blockers) do unit:Kill(false,-1) end
assert(buy(c,gold),"free berth not found")
c:PopOrder(0,1,0)
assert(c:GetOrderQueueLength()==0 and count(c:Plot())==2 and count(berth)==1,"launch failed")
print("CHECK queued ship launched on river")
berth:GetUnit(0):Kill(false,-1)
assert(buy(c,gold))
wallet=player:GetGold()
c:Purchase(u,-1,-1,gold)
assert(count(berth)==1 and player:GetGold()<wallet and count(c:Plot())==2,"purchase failed")
print("CHECK purchased ship launched on river")
berth:GetUnit(0):Kill(false,-1)
c:PushOrder(OrderTypes.ORDER_TRAIN,u,-1,0,true,false)
assert(c:GetOrderQueueLength()==1)
-- Optional isolated DB case with FaithCost=100 for UNIT_NAVAL_MILITIA.
if GameInfo.Units[u].FaithCost>0 then
 Game.FoundReligion(0,id.RELIGION_BUDDHISM,"",id.BELIEF_TITHE,id.BELIEF_FEED_WORLD,-1,-1,c)
 assert(buy(c,faith))
 local before=player:GetFaith()
 c:Purchase(u,-1,-1,faith)
 assert(player:GetFaith()<before and count(berth)==1)
 local second=player:InitUnit(u,50,15)
 assert(not buy(c,faith))
 second:Kill(false,-1)
 berth:GetUnit(0):Kill(false,-1)
 print("CHECK faith purchase launched")
end
Map.GetPlot(50,16):SetFeatureType(-1,-1)
Map.GetPlot(51,17):SetFeatureType(-1,-1)
assert(not c:IsCoastal(19) and not buy(c,gold) and not c:CanTrain(u,0,0))
c:PopOrder(0,1,0)
assert(count(berth)==0 and count(c:Plot())==2)
print("CHECK cut prevented launch")
