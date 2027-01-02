-- One turn after river_trade.lua: the ship returns once, the duplicate stays idle.
local player=Players[0]
-- Autoplay can start a land caravan between the same two cities.
for _,route in ipairs(player:GetTradeRoutes()) do
    assert(route.Domain~=DomainTypes.DOMAIN_SEA,'broken canal route still active')
end
local ships=0
for u in player:Units() do
    if u:GetUnitType()==GameInfoTypes.UNIT_CARGO_SHIP then ships=ships+1 end
end
assert(ships==2,'expected two cargo ships, got '..ships)
print('TRADE return passed')
