-- Disposable standard Continents 30021. AI-controlled units (player 1) around
-- hostile guarded military spans and a garrisoned river guard.
--
-- The AI reach estimate (TurnsToReachTarget / TacticalAnalysisMapPathValid) must
-- agree with the unit path rules:
--   * a hostile guarded military span is passable for ships (two edges in one
--     turn, never a turn boundary, never a destination);
--   * land units cannot cross a guarded span, but can still reach it to attack
--     and can use an unguarded span;
--   * a garrisoned river guard blocks enemy ships, an empty one does not.
local ai, human = Players[1], Players[0]
local ateam, hteam = ai:GetTeam(), human:GetTeam()
if not Teams[ateam]:IsAtWar(hteam) then Teams[ateam]:DeclareWar(hteam) end
assert(Teams[ateam]:IsAtWar(hteam))
local MAX = 2147483647

local river = GameInfoTypes.FEATURE_SP_GREAT_RIVER
local route = {}
for i = 1, 7 do
    local q = Map.GetPlot(30 + i, 20)
    assert(q and not q:IsCity() and q:GetNumUnits() == 0, "route tile free " .. i)
    q:SetImprovementType(-1)
    q:SetRouteType(-1)
    q:SetPlotType(PlotTypes.PLOT_LAND, false, false)
    q:SetTerrainType(GameInfoTypes.TERRAIN_GRASS, false, false)
    q:SetFeatureType(river, -1)
    q:SetOwner(ai:GetID(), -1)
    q:SetRevealed(ateam, true)
    q:SetRevealed(hteam, true)
    route[i] = q
end
-- bankA and bankB sit on opposite sides of route[4]; bankC is the land step
-- that makes route[3] a real alternate crossing from bankA to bankB.
local bankA, bankB, bankC = Map.GetPlot(34, 21), Map.GetPlot(33, 19), Map.GetPlot(33, 21)
for _, q in ipairs({bankA, bankB, bankC}) do
    q:SetImprovementType(-1)
    q:SetRouteType(-1)
    q:SetPlotType(PlotTypes.PLOT_LAND, false, false)
    q:SetTerrainType(GameInfoTypes.TERRAIN_GRASS, false, false)
    q:SetFeatureType(-1, -1)
    q:SetOwner(ai:GetID(), -1)
    q:SetRevealed(ateam, true)
    q:SetRevealed(hteam, true)
end
local site, alt = route[4], route[3]
site:SetOwner(human:GetID(), -1)
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_FORT)
alt:SetOwner(human:GetID(), -1)
alt:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_FORT)
local guard = human:InitUnit(GameInfoTypes.UNIT_WARRIOR, site:GetX(), site:GetY())
local land = ai:InitUnit(GameInfoTypes.UNIT_SWORDSMAN, bankA:GetX(), bankA:GetY())
local ship = ai:InitUnit(GameInfoTypes.UNIT_TRIREME, route[1]:GetX(), route[1]:GetY())
assert(guard:GetPlot() == site and land:GetPlot() == bankA and ship:GetPlot() == route[1])
assert(not ai:IsHuman() and not ship:IsHuman(), "AI-controlled unit")
assert(site:IsVisible(ateam), "guarded span is visible to the AI")

local function path(u, dest, moves)
    u:PopMission()
    u:SetMoves(0)
    u:PushMission(MissionTypes.MISSION_MOVE_TO, dest:GetX(), dest:GetY(), 0, 1, 0)
    u:SetMoves(moves)
    local p = u:GetActivePath()
    local e = u:GetPathEndTurnPlot()
    u:PopMission()
    return p, e
end
local function has(p, q)
    for _, n in ipairs(p) do if n.X == q:GetX() and n.Y == q:GetY() then return true end end
    return false
end
local function reach(u, dest, moves)
    u:SetMoves(moves)
    return u:GetTurnsToReachTarget(dest)
end

-- AI ship: the guarded span is crossable in one two-edge move and its reach
-- estimate is finite. Before the fix the AI estimate returned MAX_INT here.
local sp, se = path(ship, route[7], 600)
assert(#sp == 7 and has(sp, site), "AI ship crosses the guarded span")
assert(se == route[7], "AI ship ends beyond the span")
assert(reach(ship, route[7], 600) == 0, "AI estimate: one turn with moves left")
assert(reach(ship, route[7], 360) == 1, "AI estimate: one full turn")
assert(reach(ship, route[7], 120) == 2, "AI estimate: two turns")
-- The guarded span is not a legal turn boundary for the ship.
sp, se = path(ship, route[7], 40)
assert(se ~= site and se ~= route[7], "no turn boundary on the guarded span")
assert(#sp == 7, "full route still planned")
-- A guarded span cannot be a ship destination (it cannot stop there).
assert(reach(ship, site, 600) == MAX, "guarded span is not a ship destination")

-- AI land: the guarded span is not a crossing, so the land unit detours via the
-- unguarded alt span; it can still reach the guarded span itself to attack it.
local lp = path(land, bankB, 240)
assert(has(lp, alt) and not has(lp, site), "AI land detours via the open span")
assert(reach(land, bankB, 240) < MAX, "AI estimate: land detour reachable")
assert(reach(land, site, 240) < MAX, "AI estimate: guarded span attack reachable")
-- The direct guarded span works once its guard leaves.
guard:Kill(false, -1)
lp = path(land, bankB, 240)
assert(has(lp, site), "AI land uses the span once it is unguarded")
assert(reach(land, bankB, 240) < MAX, "AI estimate: open span reachable")
guard = human:InitUnit(GameInfoTypes.UNIT_WARRIOR, site:GetX(), site:GetY())

-- AI ship against a river guard: a garrison blocks passage but is attackable;
-- the empty guard is a normal passable river tile.
local rg = route[5]
rg:SetOwner(human:GetID(), -1)
rg:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_GUARD)
local rgShip = human:InitUnit(GameInfoTypes.UNIT_TRIREME, rg:GetX(), rg:GetY())
assert(reach(ship, route[7], 600) == MAX, "AI estimate: garrisoned river guard blocks")
assert(reach(ship, rg, 600) < MAX, "AI estimate: garrisoned river guard is attackable")
rgShip:Kill(false, -1)
assert(reach(ship, route[7], 600) < MAX, "AI estimate: empty river guard is passable")
sp = path(ship, route[7], 600)
assert(has(sp, rg), "AI ship passes an empty river guard")
print("CHECK fort ai path passed")
