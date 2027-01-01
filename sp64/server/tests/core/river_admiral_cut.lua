-- Run after river_admiral_setup.lua to remove the ocean outlet.
Map.GetPlot(50,16):SetFeatureType(-1,-1)
Map.GetPlot(51,17):SetFeatureType(-1,-1)
assert(not Map.GetPlot(50,14):GetPlotCity():IsCoastal(19), "expected a closed channel")
