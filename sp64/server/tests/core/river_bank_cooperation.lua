-- Standard Continents 30021. Independent workers on different banks.
local player=Players[0]
local site=Map.GetPlot(50,16)
site:SetOwner(0,-1)
local workers={}
for d=0,5 do
    local p=Map.PlotDirection(50,16,d)
    if p and not p:IsWater() and not p:IsMountain() and p:GetFeatureType()~=site:GetFeatureType() then
        p:SetOwner(0,-1)
        workers[#workers+1]=player:InitUnit(GameInfoTypes.UNIT_WORKER,p:GetX(),p:GetY())
        if #workers==2 then break end
    end
end
local a,b=workers[1],assert(workers[2])
local build=GameInfoTypes.BUILD_SPGR_CABLESTAYED
local other=GameInfoTypes.BUILD_SPGR_TIMBER
for _,id in ipairs({build,other}) do
    Teams[player:GetTeam()]:SetHasTech(GameInfoTypes[GameInfo.Builds[id].PrereqTech],true,0,false,false)
end
local data=1073741824+site:GetPlotIndex()
local total=site:GetBuildTime(build,0)
local reason,gross=site:GetRiverBuildPreview(build,true)
print("CHECK total="..total.." gross="..tostring(gross).." reason="..tostring(reason))
assert(not reason and gross==0 and site:GetImprovementType()==-1)
assert(a:CanBuild(site,build,0,1,1) and b:CanBuild(site,other,0,1,1))
a:PushMission(MissionTypes.MISSION_BUILD,build,data,0,0,1)
local first=site:GetBuildProgress(build)
local solo=site:GetBuildTurnsLeft(build,0,0,0)
assert(first>0 and first<total)
assert(not b:CanBuild(site,other,0,1,1))
assert(b:CanBuild(site,build,0,1,1))
b:PushMission(MissionTypes.MISSION_BUILD,build,data,0,0,1)
local both=site:GetBuildProgress(build)
local eta=site:GetBuildTurnsLeft(build,0,0,0)
print("CHECK progress="..first.."/"..both.." turns="..solo.."/"..eta)
assert(both>first and both<total and eta<solo)
b:PopMission()
assert(site:GetBuildTurnsLeft(build,0,0,0)>eta)
a:PopMission()
assert(site:GetBuildProgress(build)==both and site:GetBuildTurnsLeft(build,0,0,0)>4000)
assert(b:CanBuild(site,other,0,1,1))
print("CHECK paused and released")
