-- Disposable --check on a fresh Great River map, e.g. standard Continents 30021.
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
local function spawn(kind,p)
    local u=player:InitUnit(GameInfoTypes[kind],p:GetX(),p:GetY())
    assert(u and u:GetPlot()==p,kind)
    u:SetMoves(240)
    return u
end
local x,y=site:GetX(),site:GetY()
local function duel(owner,defender)
    site:SetOwner(owner,-1)
    site:SetImprovementType(-1)
    site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_STOCKADE)
    local army=spawn("UNIT_SWORDSMAN",bank)
    local guard=Players[defender]:InitUnit(GameInfoTypes.UNIT_SWORDSMAN,x,y)
    assert(guard:GetPlot()==site)
    local hp,cap,def,naval,active=site:GetBridgeHitPoints()
    local protected=owner~=0
    assert(hp==60 and naval==nil)
    if owner==-1 then assert(active==true) end
    assert((not not army:GetBridgeCombatPreview(site))==protected)
    army:PushMission(MissionTypes.MISSION_MOVE_TO,x,y,0,0,1)
    local left=site:GetBridgeHitPoints()
    print("CHECK",owner,defender,left,guard:GetDamage(),army:GetDamage())
    assert(site:GetOwner()==owner)
    if protected then
        assert(left<hp and guard:GetDamage()==0 and army:GetDamage()>0)
    else
        assert(left==hp and guard:GetDamage()>0)
    end
    guard:Kill(false,-1)
    if owner==-1 then assert(select(5,site:GetBridgeHitPoints())==false) end
    army:Kill(false,-1)
end
duel(-1,63)
duel(-1,1)
duel(0,63)
duel(1,1)
site:SetOwner(-1,-1)
site:SetImprovementType(-1)
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SPGR_STOCKADE)
local guard=Players[1]:InitUnit(GameInfoTypes.UNIT_SWORDSMAN,x,y)
for i=1,12 do
    local bow=spawn("UNIT_CROSSBOWMAN",bank)
    local before=site:GetBridgeHitPoints()
    assert(bow:CanRangeStrikeAt(x,y))
    bow:RangeStrike(x,y)
    if before==0 then
        assert(guard:GetDamage()>0)
        print("CHECK breach passed")
        break
    end
    assert(site:GetBridgeHitPoints()<before and guard:GetDamage()==0)
    bow:Kill(false,-1)
    assert(i<12)
end
