-- Disposable --check on a fresh Great River map, e.g. standard Continents 30021.
-- Owned military bridges only activate their defenses while the owner's land
-- combat unit is stationed on the span.
local player=Players[0]
local team=Teams[player:GetTeam()]
local enemy=Players[1]:GetTeam()
if not team:IsAtWar(enemy) then team:DeclareWar(enemy) end
assert(team:IsAtWar(enemy))
local site,bank
for i=0,Map.GetNumPlots()-1 do
    local p=Map.GetPlotByIndex(i)
    if p:GetFeatureType()==GameInfoTypes.FEATURE_SP_GREAT_RIVER and p:GetNumUnits()==0 then
        for d=0,5 do
            local q=Map.PlotDirection(p:GetX(),p:GetY(),d)
            if q and not q:IsWater() and not q:IsMountain() and q:GetFeatureType()~=p:GetFeatureType() and q:GetNumUnits()==0 then
                site,bank=p,q
                break
            end
        end
    end
    if site then break end
end
if not site then
    -- Headless checks may run a map without the Great River generator. Use a
    -- pair of ordinary land plots as an equivalent river crossing.
    for i=0,Map.GetNumPlots()-1 do
        local p=Map.GetPlotByIndex(i)
        if p and not p:IsWater() and not p:IsMountain() and p:GetNumUnits()==0
            and p:GetFeatureType()~=GameInfoTypes.FEATURE_SP_GREAT_RIVER then
            for d=0,5 do
                local q=Map.PlotDirection(p:GetX(),p:GetY(),d)
                if q and not q:IsWater() and not q:IsMountain() and q:GetNumUnits()==0
                    and q:GetFeatureType()~=GameInfoTypes.FEATURE_SP_GREAT_RIVER then
                    p:SetFeatureType(GameInfoTypes.FEATURE_SP_GREAT_RIVER,-1)
                    site,bank=p,q
                    break
                end
            end
        end
        if site then break end
    end
end
assert(site)
site:SetOwner(1,-1)
bank:SetOwner(1,-1)
bank:SetImprovementType(GameInfoTypes.IMPROVEMENT_FARM)
local function spawn(kind,p)
    local u=player:InitUnit(GameInfoTypes[kind],p:GetX(),p:GetY())
    assert(u and u:GetPlot()==p,kind)
    u:SetMoves(240)
    return u
end
local fort=assert(GameInfoTypes.IMPROVEMENT_SPGR_FORT)
local x,y=site:GetX(),site:GetY()
site:SetImprovementType(fort)
local bow=spawn("UNIT_ARCHER",bank)
local hp,cap,strength,guarded,active=site:GetBridgeHitPoints()
print("FORT fresh",hp,cap,strength,tostring(active))
assert(hp==80 and cap==80 and strength==22 and guarded==nil and active==false,"fresh unguarded owned bridge")
assert(not bow:GetBridgeCombatPreview(site),"unguarded bridge is not a fort target")
local walker=spawn("UNIT_SWORDSMAN",bank)
assert(walker:CanMoveOrAttackInto(site,0,1),"inactive bridge is passable")
walker:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
assert(walker:GetPlot()==site and site:GetBridgeHitPoints()==80,"empty inactive bridge entry")
walker:Kill(false,-1)

-- The owner's land guard activates the fort.
local guard=Players[1]:InitUnit(GameInfoTypes.UNIT_WARRIOR,x,y)
assert(guard:GetPlot()==site,"guard")
hp,cap,strength,guarded,active=site:GetBridgeHitPoints()
assert(hp==80 and cap==80 and strength==22 and guarded==nil and active==true,"owner guard activates")
local function preview(u, ranged)
 local damage, counter, shot, strength = u:GetBridgeCombatPreview(site)
 assert(strength and strength>0,"fort attack strength")
 assert(damage and damage>0 and damage<=site:GetBridgeHitPoints() and shot==ranged,"bridge forecast")
 assert(ranged and counter==0 or not ranged and counter>0 and counter<=12,"counter forecast")
 local before=site:GetBridgeHitPoints()
 for i=1,8 do
  local a,b=u:GetBridgeCombatPreview(site)
  assert(a==damage and b==counter and site:GetBridgeHitPoints()==before,"stable preview")
 end
 print("FORT forecast",damage,counter,shot)
end
preview(bow,true)
bow:RangeStrike(x,y)
local hurt=site:GetBridgeHitPoints()
print("FORT ranged",hurt)
assert(hurt<80 and hurt>0,"ranged")
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_ARMOUREDRAIL)
assert(site:GetBridgeHitPoints()==math.floor(hurt*110/80),"upgrade preserves damage")
assert(select(5,site:GetBridgeHitPoints())==true,"guard still activates upgraded bridge")
site:SetImprovementType(fort)
hurt=site:GetBridgeHitPoints()
bow:Kill(false,-1)
local army=spawn("UNIT_SWORDSMAN",bank)
assert(army:CanMoveOrAttackInto(site,0,1),"attack move")
preview(army,false)
army:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
print("FORT melee",site:GetBridgeHitPoints(),army:GetDamage(),army:GetMoves())
assert(site:GetBridgeHitPoints()<hurt and army:GetDamage()>0 and army:GetDamage()<=12,"melee")
assert(army:GetPlot()==bank,"held")
army:Kill(false,-1)
local observer
for i=1,16 do
 local archer=spawn("UNIT_CROSSBOWMAN",bank)
 if i==1 then preview(archer,true) end
 archer:RangeStrike(x,y)
 local left=site:GetBridgeHitPoints()
 assert(guard:GetDamage()==0,"spill")
 if left==0 then observer=archer; break end
 archer:Kill(false,-1)
end
assert(site:GetBridgeHitPoints()==0 and site:GetOwner()==1 and not site:IsImprovementPillaged(),"breach")
assert(not observer:GetBridgeCombatPreview(site),"breached preview")
site:SetImprovementPillaged(true)
assert(not site:GetBridgeHitPoints(),"pillaged")
site:SetImprovementPillaged(false)
assert(site:GetBridgeHitPoints()==10 and select(5,site:GetBridgeHitPoints())==true,"repair keeps guard active")
guard:Kill(false,-1)
assert(site:GetBridgeHitPoints()==10 and select(5,site:GetBridgeHitPoints())==false,"guard loss deactivates")
local ship=spawn("UNIT_TRIREME",site)
assert(ship:GetPlot()==site and site:GetBridgeHitPoints()==10,"ship on empty bridge")
assert(select(5,site:GetBridgeHitPoints())==false,"ship does not activate land defense")
assert(not ship:GetBridgeCombatPreview(site),"naval preview")
ship:Kill(false,-1)

-- An unguarded repaired span is passable and keeps its remaining durability.
local pass=spawn("UNIT_INFANTRY",bank)
assert(pass:CanMoveOrAttackInto(site,0,1),"repaired inactive bridge entry")
pass:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
assert(pass:GetPlot()==site and site:GetBridgeHitPoints()==10,"inactive bridge takes no fort damage")
pass:Kill(false,-1)

-- Breaching a guarded span stops the attacker on the bank; after the guard is
-- gone the empty breached span can be entered normally.
guard=Players[1]:InitUnit(GameInfoTypes.UNIT_WARRIOR,x,y)
assert(guard:GetPlot()==site and select(5,site:GetBridgeHitPoints())==true,"second guard")
local assault=spawn("UNIT_INFANTRY",bank)
assault:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
print("FORT assault",site:GetBridgeHitPoints(),assault:GetPlot()==site)
assert(site:GetBridgeHitPoints()==0 and assault:GetPlot()==bank and guard:GetDamage()==0,"garrison holds after breach")
guard:Kill(false,-1)
local follow=spawn("UNIT_INFANTRY",bank)
follow:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
assert(follow:GetPlot()==site and site:GetBridgeHitPoints()==0,"breach advance after guard leaves")
follow:Kill(false,-1)
assault:Kill(false,-1)
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_STOCKADE)
assert(site:GetBridgeHitPoints()==0,"breach survives conversion")
for _,row in ipairs({{"STOCKADE",60,14},{"FORT",80,22},{"ARMOUREDRAIL",110,65},{"BUNKER",140,115}}) do
 site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_TIMBER)
 assert(not site:GetBridgeHitPoints(),"civilian")
 site:SetImprovementType(GameInfoTypes["IMPROVEMENT_SPGR_"..row[1]])
 local current,max,def,g,a=site:GetBridgeHitPoints()
 assert(current==row[2] and max==current and def==row[3],row[1])
 assert(g==nil and a==false,row[1].." inactive without owner guard")
 site:SetImprovementPillaged(true)
 assert(not site:GetBridgeHitPoints())
 site:SetImprovementPillaged(false)
 assert(site:GetBridgeHitPoints()==10,"repair "..row[1])
end
-- A damaged span still repairs, but a breach is not instantly restored on
-- ownership change: recovering from zero still needs a garrisoned turn.
guard=Players[1]:InitUnit(GameInfoTypes.UNIT_WARRIOR,x,y)
assert(guard:GetPlot()==site and select(5,site:GetBridgeHitPoints())==true,"end guard")
local finisher=spawn("UNIT_INFANTRY",bank)
finisher:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
assert(site:GetBridgeHitPoints()==0,"final breach")
guard:Kill(false,-1)
finisher:Kill(false,-1)
site:SetOwner(0,-1)
spawn("UNIT_INFANTRY",site)
assert(site:GetBridgeHitPoints()==0,"no instant recovery")
observer:Kill(false,-1)
print("FORT breached bunker",x,y)
print("CHECK fort bridge passed")
