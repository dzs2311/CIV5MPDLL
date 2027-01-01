#pragma once
#include <stdint.h>

// Read only. Offsets are relative to the list elements (including the
// two link words). The render handle is a host/index pair, not an art slot.
namespace RiverFigures {
struct Link {
    int32_t owner, id;
    uint32_t host, index, figures, count, formation, origin;
    uint64_t handle() const { return (uint64_t(host)<<32)|index; }
    uint32_t matrix(unsigned member) const {
        return member<count ? figures+member*0xb0 : 0;
    }
};
inline bool span(uint32_t p, uint32_t n) {
    return p>=65536 && !(p&3) && p<=UINT32_MAX-n;
}
template<class Read>
bool resolve(Read read, uint32_t element, Link& out) {
    out={};
    if(!span(element,0x344) || !(read(element+4)&0x80000000u)) return false;
    Link l={int32_t(read(element+0x2f8)),int32_t(read(element+0x2f4)),
            read(element+0x2d8),read(element+0x2dc),0,read(element+0xc),read(element+8),element+0x2e0};
    if(l.owner<0 || l.owner>=64 || l.id<0 || !l.count || l.count>32 ||
       !span(l.formation,l.count*44) || !span(l.host,0xc14) || l.index>=65536) return false;
    const uint32_t pool=read(l.host+0xc10);
    if(!span(pool,16)) return false;
    const uint32_t base=read(pool+8), size=read(pool+12);
    if(size>65536 || l.index>=size || !span(base,size*0x380)) return false;
    const uint32_t row=base+l.index*0x380;
    if(!(read(row+4)&0x80000000u) || read(row+0x10)!=l.count) return false;
    const uint32_t model=read(row+0x4c);
    if(!span(model,0x60) || !read(model+0x5c)) return false;
    const uint32_t data=read(model+0x18);
    if(!span(data,0xc0+l.count*0xb0)) return false;
    l.figures=data+0xc0;
    if(read(element+0x2d8)!=l.host || read(element+0x2dc)!=l.index ||
       read(element+0x2f4)!=uint32_t(l.id) || read(element+0x2f8)!=uint32_t(l.owner) ||
       !(read(element+4)&0x80000000u) || read(row+0x4c)!=model ||
       read(element+8)!=l.formation || read(element+12)!=l.count ||
       !(read(row+4)&0x80000000u) || read(l.host+0xc10)!=pool ||
       read(pool+8)!=base || read(model+0x18)!=data) return false;
    out=l;
    return true;
}

// Resolve by the actual unit key before batching. Return nothing on a
// duplicate live record (e.g. simultaneous old/new art during embark).
template<class Read>
bool lookup(Read read, uint32_t sim, int owner, int id, Link& out) {
    out={};
    if(!span(sim,0xe8) || owner<0 || owner>=64 || id<0) return false;
    const uint32_t base=read(sim+0xd0), size=read(sim+0xd4);
    if(!size || size>65536 || !span(base,size*0x344)) return false;
    uint32_t found=0;
    for(uint32_t i=0;i<size;++i) {
        const uint32_t a=base+i*0x344;
        if(!(read(a+4)&0x80000000u) || read(a+0x2f4)!=uint32_t(id) ||
           read(a+0x2f8)!=uint32_t(owner)) continue;
        if(found) return false;
        found=a;
    }
    Link candidate;
    if(!found || !resolve(read,found,candidate) ||
       candidate.owner!=owner || candidate.id!=id) return false;
    for(uint32_t i=0;i<size;++i) {
        const uint32_t a=base+i*0x344;
        if(a!=found && (read(a+4)&0x80000000u) &&
           read(a+0x2d8)==candidate.host && read(a+0x2dc)==candidate.index) return false;
    }
    if(read(sim+0xd0)!=base || read(sim+0xd4)!=size) return false;
    out=candidate;
    return true;
}
}
