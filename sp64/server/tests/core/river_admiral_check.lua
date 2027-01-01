local river = Map.GetPlot(50,14):GetPlotCity()
local open = river:IsCoastal(19)
local target = open and river:Plot() or Map.GetPlot(30,4)
local found = false
for unit in Players[1]:Units() do
    if unit:GetUnitType()==GameInfoTypes.UNIT_GREAT_ADMIRAL then
        print("CHECK ocean access="..tostring(open).." admiral="..unit:GetX()..","..unit:GetY())
        assert(unit:GetPlot()==target, "unexpected admiral port")
        found = true
    end
end
assert(found, "missing admiral")
