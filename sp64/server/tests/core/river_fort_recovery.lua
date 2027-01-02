-- On disposable Continents 30021, load river_fort_bridge's turn-zero save.
-- Set this file as BOTH lua_probe and lua_test. Advance one turn and save,
-- reloading each result. On turn 1 branch with river_fort_relief.lua as
-- an additional lua_probe BEFORE this one. Run to turn 2 (hold) or 3 (relief).
local p=Map.GetPlot(50,15)
local hp,cap,def=p:GetBridgeHitPoints()
assert(cap==140 and def==115 and p:GetOwner()==0,"bunker save")
assert(p:GetNumUnits()==1,"guard moved")
local u=p:GetUnit(0)
local turn=Game.GetGameTurn()
if not FortWatch then
    if turn==0 then
        -- Keep autoplay from moving the garrison off the isolated test site.
        for d=0,5 do
            local q=Map.PlotDirection(50,15,d)
            q:SetFeatureType(-1,-1)
            q:SetPlotType(PlotTypes.PLOT_MOUNTAIN,false,false)
        end
    end
    assert(hp==0,"breach lost on reload")
    FortWatch={turn=turn,id=u:GetID()}
    u:FinishMoves()
else
    assert(turn==FortWatch.turn+1 and u:GetID()==FortWatch.id,"guard continuity")
    local expected=(turn<2 or FortRelieved) and 0 or 10
    assert(hp==expected,"recovery "..tostring(hp))
    print("FORT recovery",turn,hp,u:GetID())
end
