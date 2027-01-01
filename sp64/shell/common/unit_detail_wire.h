#pragma once
#include <stdint.h>
namespace native_detail {
constexpr unsigned MaxBytes=64u*1024*1024, MaxMaps=256, MaxLevels=14;
constexpr wchar_t Mapping[]=L"Local\\SP64.UnitDetail.v1.%u";
struct Entry {
    uint64_t diffuse;
    float strength, green;
    uint32_t width,height,format,levels,offset[MaxLevels],pitch[MaxLevels];
};
struct Header {
    volatile long version;
    uint32_t count,used,reserved;
    Entry maps[MaxMaps];
};
static_assert(sizeof(Entry)==144,"unit detail wire layout");
}
