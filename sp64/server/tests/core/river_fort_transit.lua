-- Disposable Great River map. Pick a crossing without an alternate two-step water route.
local team = Teams[Players[0]:GetTeam()]
local foe = Players[1]:GetTeam()
if not team:IsAtWar(foe) then team:DeclareWar(foe) end
assert(team:IsAtWar(foe))
local function adjacent(p,d) return Map.PlotDirection(p:GetX(),p:GetY(),d) end
local function river(p)
    return p and p:GetFeatureType()==GameInfoTypes.FEATURE_SP_GREAT_RIVER and p:GetNumUnits()==0
end
local function find()
    for i=0,Map.GetNumPlots()-1 do
        local p=Map.GetPlotByIndex(i)
        if river(p) then
            for d=0,2 do
                local a,b=adjacent(p,d),adjacent(p,d+3)
                if river(a) and river(b) then return a,p,b end
            end
        end
    end
end
local a,p,b=find()
assert(a,"need straight river")
p:SetOwner(1,-1)
p:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_FORT)
local guard=Players[1]:InitUnit(GameInfoTypes.UNIT_WARRIOR,p:GetX(),p:GetY())
local ship=Players[0]:InitUnit(GameInfoTypes.UNIT_TRIREME,a:GetX(),a:GetY())
assert(guard:GetPlot()==p and ship:GetPlot()==a)
assert(not ship:GetBridgePassage(a) and not guard:GetBridgePassage(p))
ship:SetMoves(600)
assert(ship:GetBridgePassage(p)=="GUARD" and ship:GetMoves()==600,"guard preview")
ship:SetMoves(1)
assert(ship:GetBridgePassage(p)=="WAIT","wait preview")
local function go(dest,moves)
    ship:SetMoves(moves)
    ship:PushMission(MissionTypes.MISSION_MOVE_TO,dest:GetX(),dest:GetY(),0,0,1)
    print("FORT transit",ship:GetX(),ship:GetY(),ship:GetMoves())
end
go(p,600)
assert(ship:GetPlot()==a and guard:GetDamage()==0,"no landing")
local function block(q)
    local vessel=Players[1]:InitUnit(GameInfoTypes.UNIT_TRIREME,q:GetX(),q:GetY())
    assert(vessel:GetPlot()==q)
    if q==p then assert(ship:GetBridgePassage(p)=="BLOCKED","enemy ship preview") end
    go(b,120)
    -- An alternate route is legal. The shortcut through the occupied tile is not.
    assert(ship:GetPlot()~=p and ship:GetPlot()~=b and vessel:GetDamage()==0 and guard:GetDamage()==0,"blocked transit")
    ship:Kill(false,-1)
    vessel:Kill(false,-1)
    ship=Players[0]:InitUnit(GameInfoTypes.UNIT_TRIREME,a:GetX(),a:GetY())
end
block(p)
block(b)
go(b,1)
assert(ship:GetPlot()==a,"insufficient movement")
go(b,600)
assert(ship:GetPlot()==b and ship:GetMoves()<600,"through")
local forward=600-ship:GetMoves()
assert(guard:GetPlot()==p and guard:GetDamage()==0 and p:GetBridgeHitPoints()==80,"intact")
go(a,600)
assert(ship:GetPlot()==a,"return")
local reverse=600-ship:GetMoves()
assert(forward>1 and reverse>1)
go(b,forward-1)
assert(ship:GetPlot()==a,"one short")
go(b,forward)
assert(ship:GetPlot()==b and ship:GetMoves()==0,"exact cost")
guard:Kill(false,-1)
assert(ship:GetBridgePassage(p)=="OPEN","open preview")
go(p,600)
assert(ship:GetPlot()==p,"empty bridge")
local first=600-ship:GetMoves()
go(a,600)
assert(ship:GetPlot()==a and first+600-ship:GetMoves()==reverse,"normal two-step cost")
print("CHECK fort transit passed")
