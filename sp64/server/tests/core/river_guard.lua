-- Disposable Continents 30021. A straight test reach and one firing position.
local id=assert(GameInfoTypes.IMPROVEMENT_SPGR_GUARD)
local own,enemy=Players[0],Players[1]
local team,foe=own:GetTeam(),enemy:GetTeam()
if not Teams[team]:IsAtWar(foe) then Teams[team]:DeclareWar(foe) end
local function tile(x,y,river)
    local p=Map.GetPlot(x,y)
    assert(not p:IsCity() and p:GetNumUnits()==0)
    p:SetImprovementType(-1)
    p:SetPlotType(PlotTypes.PLOT_LAND,false,false)
    p:SetTerrainType(GameInfoTypes.TERRAIN_GRASS,false,false)
    p:SetFeatureType(river and GameInfoTypes.FEATURE_SP_GREAT_RIVER or -1,-1)
    p:SetOwner(1,-1)
    return p
end
local reach={}
for i=1,7 do reach[i]=tile(30+i,20,true) end
local p,bank=reach[3],tile(33,19,false)
local function spawn(player,kind,q)
    local u=player:InitUnit(GameInfoTypes[kind],q:GetX(),q:GetY())
    assert(u and u:GetPlot()==q,kind)
    u:SetMoves(600)
    return u
end
local function ship() return spawn(own,"UNIT_TRIREME",reach[2]) end
local a=ship()
local archer=spawn(own,"UNIT_ARCHER",bank)
local function status(cap,def,guard)
    local hp,max,str,occupied=p:GetBridgeHitPoints()
    print("GUARD status",hp,max,str,occupied)
    assert(max==cap and str==def and occupied==guard,"guard stats")
    return hp
end
p:SetImprovementType(id)
assert(status(70,28,false)==70)
assert(not reach[6]:CanHaveImprovement(id,foe,false),"three steps")
assert(reach[7]:CanHaveImprovement(id,foe,false),"four steps")
assert(not a:GetBridgeCombatPreview(p) and not a:GetBridgePassage(p))
for _,kind in ipairs({"UNIT_CARGO_SHIP","UNIT_WARRIOR"}) do
    local visitor=spawn(enemy,kind,p)
    assert(status(70,28,false)==70 and not archer:GetBridgeCombatPreview(p),kind)
    visitor:Kill(false,-1)
end
a:PushMission(MissionTypes.MISSION_MOVE_TO,33,20,0,0,1)
assert(a:GetPlot()==p and p:GetBridgeHitPoints()==70,"empty fort")
a:Kill(false,-1)
a=ship()
p:SetImprovementType(-1)
local g=spawn(enemy,"UNIT_TRIREME",p)
local base=g:GetMaxDefenseStrength(p,a,false)
p:SetImprovementType(id)
local full=g:GetMaxDefenseStrength(p,a,false)
print("GUARD defense",base,full,g:GetBaseCombatStrength())
assert(full-base==50*g:GetBaseCombatStrength(),"one naval bonus")
assert(status(70,28,true)==70)
assert(not a:CanMoveThrough(p),"blockade")
assert(a:GetBridgeCombatPreview(p),"naval attack")
assert(archer:GetBridgeCombatPreview(p),"shore attack")
a:PushMission(MissionTypes.MISSION_MOVE_TO,33,20,0,0,1)
local damaged=status(70,28,true)
assert(damaged<70 and damaged>0 and g:GetDamage()==0 and a:GetPlot()==reach[2],"no spill")
g:Kill(false,-1)
assert(status(70,28,false)==damaged and not archer:GetBridgeCombatPreview(p),"withdrawal")
g=spawn(enemy,"UNIT_TRIREME",p)
for i=1,32 do
    archer:RangeStrike(33,20)
    archer:Kill(false,-1)
    archer=spawn(own,"UNIT_CROSSBOWMAN",bank)
    if p:GetBridgeHitPoints()==0 then break end
end
assert(status(70,28,true)==0 and g:GetDamage()==0,"breach")
assert(not archer:GetBridgeCombatPreview(p) and archer:CanRangeStrikeAt(33,20),"ordinary attack")
assert(g:GetMaxDefenseStrength(p,a,false)-base==15*g:GetBaseCombatStrength(),"cover")
archer:RangeStrike(33,20)
assert(g:GetDamage()>0 and p:GetBridgeHitPoints()==0,"target ship after breach")
g:SetDamage(0,-1)
p:SetImprovementPillaged(true)
assert(not p:GetBridgeHitPoints() and g:GetMaxDefenseStrength(p,a,false)==base,"ruins")
p:SetImprovementPillaged(false)
local hp=status(70,28,true)
assert(hp==10)
for _,t in ipairs({{"STEAM_POWER",95,65},{"ELECTRICITY",110,100},{"RADAR",125,145}}) do
    Teams[foe]:SetHasTech(GameInfoTypes["TECH_"..t[1]],true,1,false,false)
    assert(status(t[2],t[3],true)==math.floor(hp*t[2]/70),"rescale")
end
print("CHECK river guard passed")
