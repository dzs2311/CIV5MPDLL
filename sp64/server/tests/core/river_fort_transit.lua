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
-- Queue without executing, then preview with just under the two-edge budget.
ship:SetMoves(0)
ship:PushMission(MissionTypes.MISSION_MOVE_TO,b:GetX(),b:GetY(),0,1,0)
for _,moves in ipairs({forward-1,1,forward,forward+1}) do
    ship:SetMoves(moves)
    local path=ship:GetActivePath()
    assert(#path==3,"crossing path "..#path)
    local wait=moves<forward
    local turn=wait and 2 or 1
    print("FORT preview",moves,path[2].Turn,path[3].Turn,path[3].RemainingMovement)
    assert(ship:GetPathEndTurnPlot()==(wait and a or b),"wrong turn endpoint")
    assert(path[2].Turn==turn and path[3].Turn==turn,"split crossing")
    assert(path[3].RemainingMovement==(wait and ship:MaxMoves() or moves)-forward,"exit budget")
    assert(ship:GetMoves()==moves and ship:GetPlot()==a,"preview side effect")
end
ship:PopMission()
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
ship:Kill(false,-1)
p:SetImprovementType(-1)
-- Synthetic straight reach, with the legal four-hex interval between spans.
local route={}
for i=1,7 do
    local q=Map.GetPlot(30+i,20)
    assert(not q:IsCity() and q:GetNumUnits()==0)
    q:SetPlotType(PlotTypes.PLOT_LAND,false,false)
    q:SetTerrainType(GameInfoTypes.TERRAIN_GRASS,false,false)
    q:SetFeatureType(GameInfoTypes.FEATURE_SP_GREAT_RIVER,-1)
    assert(river(q))
    route[i]=q
end
local function crossing(i,kind)
    local q=route[i]
    q:SetOwner(1,-1)
    q:SetImprovementType(GameInfoTypes["IMPROVEMENT_SPGR_"..kind])
    return Players[1]:InitUnit(GameInfoTypes.UNIT_WARRIOR,q:GetX(),q:GetY())
end
local g1=crossing(2,"STOCKADE")
local g2=crossing(6,"BUNKER")
ship=Players[0]:InitUnit(GameInfoTypes.UNIT_TRIREME,route[1]:GetX(),route[1]:GetY())
ship:SetMoves(0)
ship:PushMission(MissionTypes.MISSION_MOVE_TO,route[7]:GetX(),route[7]:GetY(),0,1,0)
ship:SetMoves(1200)
local planned=ship:GetActivePath()
assert(#planned==7,"route length "..#planned)
for _,i in ipairs({2,6}) do
    assert(planned[i].X==route[i]:GetX() and planned[i].Y==route[i]:GetY(),"missed bridge "..i)
end
ship:PopMission()
go(route[7],1200)
assert(ship:GetPlot()==route[7] and g1:GetDamage()==0 and g2:GetDamage()==0,"two crossings")
g1:Kill(false,-1)
g2:Kill(false,-1)
crossing(2,"ARMOUREDRAIL")
crossing(6,"FORT")
go(route[1],1200)
assert(ship:GetPlot()==route[1],"reverse crossings")
print("CHECK fort transit passed")
