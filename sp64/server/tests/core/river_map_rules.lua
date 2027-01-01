-- Disposable Continents maps with known rivers. Check actual contiguous channel lengths.
local gr = assert(GameInfoTypes.FEATURE_SP_GREAT_RIVER)
local rules = {}
for row in GameInfo.Defines() do rules[row.Name] = tonumber(row.Value) end
local prefix = Map.GetNumPlots() < rules.SPGR_MAP_SMALL_BELOW and "SPGR_MAP_SMALL_" or "SPGR_MAP_"
local low, high = rules[prefix.."MIN_LENGTH"], rules[prefix.."MAX_LENGTH"]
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
        assert(#queue>=low and #queue<=high, "unexpected channel length "..#queue)
        count, tiles = count+1, tiles+#queue
    end
end
print("CHECK channels="..count.." tiles="..tiles.." length="..low.."-"..high)
assert((count==0)==(rules.SPGR_MAP_AREA_QUOTA==0 and rules.SPGR_MAP_LARGE_AREA_QUOTA==0))
