-- P5headless standard.json (30021/40021), fresh map, --check with --steps 0.
local p = Players[1]
local a = p:InitCity(50,14)
local b = p:InitCity(52,18)
local closed = p:InitCity(20,26)
local coast = p:InitCity(30,4)
for x=47,54 do
    for y=13,21 do Map.GetPlot(x,y):SetRevealed(p:GetTeam(),true) end
end
local harbor = GameInfoTypes.BUILDING_HARBOR
local river = GameInfoTypes.FEATURE_SP_GREAT_RIVER
local cut1, cut2 = Map.GetPlot(50,16), Map.GetPlot(51,17)
assert(cut1:GetFeatureType()==river and cut2:GetFeatureType()==river)
local failures = 0
local income
local function check(tag, open, linked)
    local path = p:IsCapitalConnectedToCity(b)
    local flag = b:IsConnectedToCapital()
    local gold = p:GetCityConnectionGoldTimes100()
    print("CHECK "..tag.." coast="..tostring(a:IsCoastal(19)).." path="..tostring(path).." flag="..tostring(flag).." gold="..gold)
    if a:IsCoastal(19)~=open or path~=linked or flag~=linked
        or not coast:IsCoastal(19) or closed:IsCoastal(19)
        or gold~=(linked and (income or gold) or 0) or (linked and gold<=0) then failures=failures+1 end
end
a:SetNumRealBuilding(harbor,1)
check("one",true,false)
b:SetNumRealBuilding(harbor,1)
check("both",true,true)
income = p:GetCityConnectionGoldTimes100()
b:SetNumRealBuilding(harbor,0)
check("removed",true,false)
b:SetNumRealBuilding(harbor,1)
check("rebuilt",true,true)
cut1:SetFeatureType(-1,-1)
cut2:SetFeatureType(-1,-1)
check("cut",false,false)
cut1:SetFeatureType(river,-1)
cut2:SetFeatureType(river,-1)
check("restored",true,true)
assert(failures==0, "stale river port state")
