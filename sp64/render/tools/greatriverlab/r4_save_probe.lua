-- Read-only map probe used with run_server.py --lua-probe on a loaded save.
-- Prints terrain / feature / river flags for the R4 visual-case coordinates.
local coords = {
  {67,18},{66,18},{65,19},{65,20},{66,20},{67,20},{67,17},{66,17},
  {26,52},{25,53},{24,53},{27,52},
  {113,59},{112,59},{111,57},{111,58},{113,60},{112,60},{113,61},{114,61},
  {46,41},{47,41},{46,40},{46,42}
}
local function b(v) if v then return 1 else return 0 end end
for _, c in ipairs(coords) do
  local p = Map.GetPlot(c[1], c[2])
  if p then
    print(string.format("PROBE %d,%d terrain=%d plotType=%d feature=%d riverside=%d W=%d NW=%d NE=%d fresh=%d",
      c[1], c[2], p:GetTerrainType(), p:GetPlotType(), p:GetFeatureType(),
      b(p:IsRiverSide()), b(p:IsWOfRiver()), b(p:IsNWOfRiver()), b(p:IsNEOfRiver()), b(p:IsFreshWater())))
  else
    print(string.format("PROBE %d,%d missing", c[1], c[2]))
  end
end
