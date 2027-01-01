-- Continents STANDARD QUICK EMPEROR, map/sync 30021/40021, Great River on.
-- --setup river_admiral_setup.lua --steps 1 --check river_admiral_check.lua
-- Optional second --setup river_admiral_cut.lua for the closed-channel control.
local p = Players[1]
local river = p:InitCity(50,14)
local coast = p:InitCity(30,4)
assert(river:IsCoastal(19) and coast:IsCoastal(19), "expected two ocean ports")
for d=0,5 do
    assert(not Map.PlotDirection(50,14,d):IsWater(), "need a river-only port")
end
coast:SetDamage(100)
local id = GameInfoTypes
local a = p:InitUnit(id.UNIT_GREAT_ADMIRAL,30,4,id.UNITAI_ADMIRAL)
assert(a and a:GetPlot()==coast:Plot(), "admiral must start in the damaged port")
