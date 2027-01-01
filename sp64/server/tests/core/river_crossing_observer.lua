-- Pass as --setup to check_core.py after enabling SP Great River.
-- Observe the sites without spawning workers, granting techs or changing routes.
local sites = {}
local river = assert(GameInfoTypes.FEATURE_SP_GREAT_RIVER)
local ferry = assert(GameInfoTypes.IMPROVEMENT_SP_FERRY)
local timber = assert(GameInfoTypes.BUILD_SPGR_TIMBER)
for i = 0, Map.GetNumPlots() - 1 do
    local p = Map.GetPlotByIndex(i)
    if p:GetFeatureType() == river then
        sites[#sites+1] = {plot=p}
    end
end
assert(#sites > 0, "No Great River on test map")
local function bank(p, id)
    if not p or p:GetOwner() ~= id or p:IsWater() or p:IsMountain() or p:GetFeatureType() == river then return "-" end
    if p:IsCity() then return "C" end
    if p:GetRouteType() >= 0 and not p:IsRoutePillaged() then return "R" end
    return p:IsBeingWorked() and "W" or "L"
end
GameEvents.PlayerDoTurn.Add(function(id)
    for _, site in ipairs(sites) do
        local p = site.plot
        if p:GetOwner() == id then
            local imp = p:GetImprovementType()
            local name = imp >= 0 and GameInfo.Improvements[imp].Type or "none"
            local key = id .. " " .. name
            if imp == ferry then
                local banks = ""
                for d=0,5 do
                    banks = banks .. bank(Map.PlotDirection(p:GetX(),p:GetY(),d), id)
                end
                key = key .. " banks=" .. banks .. " timber=" .. tostring(Players[id]:CanBuild(p,timber,0,0,1))
            end
            if key ~= site.last and (imp >= 0 or site.active) then
                print("CHECK riverTurn=" .. Game.GetGameTurn() .. " site=" .. p:GetX() .. "," .. p:GetY() .. " owner=" .. key)
            end
            site.last, site.active = key, imp >= 0
        end
    end
end)
