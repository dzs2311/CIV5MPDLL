-- Disposable, turn-zero direct-mode scenario, standard Continents seed 30021.
local player=Players[0]
local team=Teams[player:GetTeam()]
team:SetHasTech(GameInfoTypes.TECH_AGRICULTURE,true,0,false,false)
local site=Map.GetPlot(50,16)
assert(site:GetFeatureType()==GameInfoTypes.FEATURE_SP_GREAT_RIVER)
local bank
for d=0,5 do
 local p=Map.PlotDirection(50,16,d)
 if p and not p:IsWater() and not p:IsMountain() and p:GetFeatureType()~=site:GetFeatureType() then bank=p break end
end
assert(bank)
site:SetOwner(0,-1)
bank:SetOwner(0,-1)
local worker=player:InitUnit(GameInfoTypes.UNIT_WORKER,bank:GetX(),bank:GetY())
local names={'SPGR_TIMBER','SPGR_STOCKADE','SP_BRIDGE','SPGR_FORT','SPGR_RAIL','SPGR_ARMOUREDRAIL','SPGR_CABLESTAYED','SPGR_BUNKER'}
for _,key in ipairs(names) do
 local build=GameInfo.Builds['BUILD_'..key]
 team:SetHasTech(GameInfoTypes[build.PrereqTech],true,0,false,false)
end
-- Optional test override: distance 3 for bridges, 1 for ferry.
-- Replace timber -> stone with timber -> fort in the allowed path table.
local custom=GameInfo.Improvements.IMPROVEMENT_SPGR_TIMBER.RiverCrossingMinDistance==3
local function allowed(k)
 return worker:CanBuild(site,GameInfoTypes['BUILD_'..k],0,0,1)
end
local count=0
for old,k in ipairs(names) do
 site:SetImprovementType(GameInfoTypes['IMPROVEMENT_'..k])
 for target,nextKey in ipairs(names) do
  if old~=target then
   local a,b=math.ceil(old/2),math.ceil(target/2)
   local expected=(a==b or (a<b and old%2==target%2))
   if custom and old==1 and (target==3 or target==4) then expected=target==4 end
   assert(allowed(nextKey)==expected,k..' to '..nextKey)
   local reason,gross=site:GetRiverBuildPreview(GameInfoTypes['BUILD_'..nextKey],true)
   assert((expected and not reason and gross~=nil) or (not expected and reason=="TXT_KEY_SPGR_PATH"),tostring(reason))
   count=count+1
  end
 end
end
site:SetImprovementType(GameInfoTypes.IMPROVEMENT_SP_FERRY)
for _,k in ipairs(names) do assert(allowed(k),'ferry to '..k) end
site:SetImprovementType(-1)
assert(allowed("SP_FERRY") and allowed("SPGR_TIMBER"),"empty site")
local seen={[site:GetPlotIndex()]=true}
local edge={site}
for distance=1,4 do
 local frontier={}
 for _,p in ipairs(edge) do
  for d=0,5 do
   local q=Map.PlotDirection(p:GetX(),p:GetY(),d)
   if q and q:GetFeatureType()==site:GetFeatureType() and not seen[q:GetPlotIndex()] then
    seen[q:GetPlotIndex()]=true
    frontier[#frontier+1]=q
   end
  end
 end
 local other=assert(frontier[1],'missing river distance '..distance)
 assert(other:GetImprovementType()==-1)
 for _,first in ipairs({'SP_FERRY','SPGR_TIMBER'}) do
  other:SetImprovementType(GameInfoTypes['IMPROVEMENT_'..first])
  for _,second in ipairs({'SP_FERRY','SPGR_TIMBER'}) do
   local both=first==second and first=='SPGR_TIMBER'
   local limit=both and (custom and 3 or 4) or (custom and 1 or 2)
   assert(allowed(second)==(distance>=limit),first..' then '..second..' distance '..distance)
   local reason=site:GetRiverBuildPreview(GameInfoTypes['BUILD_'..second],false)
   assert((reason=="TXT_KEY_SPGR_SPACING")==(distance<limit))
  end
  other:SetImprovementType(-1)
 end
 edge=frontier
end
print('CHECK upgrades='..count..' ferry=8 spacing=16 custom='..tostring(custom))
