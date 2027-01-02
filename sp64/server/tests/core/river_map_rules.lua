-- Disposable Continents maps with known rivers. Check actual contiguous channel lengths.
local gr = assert(GameInfoTypes.FEATURE_SP_GREAT_RIVER)
local rules = {}
for row in GameInfo.Defines() do rules[row.Name] = tonumber(row.Value) end
local prefix = Map.GetNumPlots() < rules.SPGR_MAP_SMALL_BELOW and "SPGR_MAP_SMALL_" or "SPGR_MAP_"
local low, high = rules[prefix.."MIN_LENGTH"], rules[prefix.."MAX_LENGTH"]
local allowShort = prefix=="SPGR_MAP_" and low==6 and rules.SPGR_MAP_ALLOW_SHORT_FALLBACK~=0
local areas, short = {}, {}
local seen, count, tiles = {}, 0, 0
for i=0,Map.GetNumPlots()-1 do
    local p = Map.GetPlotByIndex(i)
    if not seen[i] and p:GetFeatureType()==gr then
        local queue, j = {p}, 1
        seen[i] = true
        while j<=#queue do
            local q = queue[j]
            for d=0,5 do
                local a = Map.PlotDirection(q:GetX(),q:GetY(),d)
                if a and a:GetFeatureType()==gr then
                    local k = a:GetPlotIndex()
                    if not seen[k] then seen[k]=true; queue[#queue+1]=a end
                end
            end
            j=j+1
        end
        local id=p:GetArea()
        areas[id]=(areas[id] or 0)+1
        if #queue<low then
            assert(allowShort and #queue==5, "unexpected short channel "..#queue)
            short[id]=true
        end
        assert(#queue<=high, "unexpected channel length "..#queue)
        count, tiles = count+1, tiles+#queue
    end
end
for id in pairs(short) do assert(areas[id]==1,"fallback must be the only river on its landmass") end
print("CHECK channels="..count.." tiles="..tiles.." length="..low.."-"..high)
assert((count==0)==(rules.SPGR_MAP_AREA_QUOTA==0 and rules.SPGR_MAP_LARGE_AREA_QUOTA==0))
