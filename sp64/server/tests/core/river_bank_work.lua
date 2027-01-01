-- Standard Continents, seed 30021. Replaying the visual must not reissue the order.
local player=Players[0]
local site=Map.GetPlot(50,16)
local bank
for d=0,5 do
    local p=Map.PlotDirection(50,16,d)
    if p and not p:IsWater() and not p:IsMountain() and p:GetFeatureType()~=site:GetFeatureType() then bank=p break end
end
local worker=player:InitUnit(GameInfoTypes.UNIT_WORKER,bank:GetX(),bank:GetY())
local build=GameInfoTypes.BUILD_SP_FERRY
Teams[player:GetTeam()]:SetHasTech(GameInfoTypes[GameInfo.Builds[build].PrereqTech],true,0,false,false)
site:SetOwner(0,-1)
bank:SetOwner(0,-1)
assert(not worker:RefreshBankWorkAnimation())
assert(worker:CanBuild(site,build,0,1,1))
worker:PushMission(MissionTypes.MISSION_BUILD,build,1073741824+site:GetPlotIndex(),0,0,1)
local progress,gold,moves=site:GetBuildProgress(build),player:GetGold(),worker:MovesLeft()
print("CHECK build="..worker:GetBuildType().." target="..worker:GetBuildType(1).." progress="..progress)
assert(progress>0 and worker:GetBuildType()==build and worker:GetBuildType(1)==site:GetPlotIndex())
assert(worker:RefreshBankWorkAnimation())
assert(worker:GetBuildType()==build and worker:GetBuildType(1)==site:GetPlotIndex())
assert(site:GetBuildProgress(build)==progress and player:GetGold()==gold and worker:MovesLeft()==moves)
