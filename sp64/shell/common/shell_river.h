#pragma once
#include "shell_shared.h"
#include <cstring>
#include "vp_frame.h"

// One complete batch fits between the mode and camera blocks.
// No pointers or executable-specific indices cross the process boundary.
namespace RiverWire {
constexpr unsigned offset=608, capacity=12;
struct Target {
    int32_t owner,id,plot;
    uint32_t flags; // bits 0/1: embarked, moving. Bits 8..15: scale percent.
    float x,y,z,yaw;
};
struct Snapshot {
    uint32_t magic,server,client,grid,tick,count;
    Target rows[capacity];
};
struct Block { volatile LONG sequence; Snapshot data; };
static_assert(sizeof(Target)==32 && sizeof(Block)==412,"river wire layout");
static_assert(SP64SHELL_MODE_OFFSET+sizeof(VPShellMode)<=offset &&
              offset+sizeof(Block)<=SP64SHELL_CAMERA_OFFSET,"river block overlap");
inline Block* block(VPShellHeader* h) {
    return reinterpret_cast<Block*>(reinterpret_cast<char*>(h)+offset);
}
// Ring owns the .Frame server block. Never fall back to a stale texture PID.
inline uint32_t serverId(const VPShellHeader* h,bool ring,const VPFrameServer* frame) {
    if(!h) return 0;
    if(!ring) return h->serverPid;
    if(!frame || frame->magic!=VPFRAME_MAGIC || frame->version!=VPFRAME_VERSION ||
       frame->state!=VPFS_READY) return 0;
    return frame->serverPid;
}
inline void publish(VPShellHeader* h,uint32_t pid,Snapshot& s) {
    if(!h || !h->clientPid || pid!=GetCurrentProcessId()) return;
    s.magic=0x32565247u;
    s.server=pid; s.client=h->clientPid;
    s.tick=GetTickCount();
    Block* b=block(h);
    LONG base=InterlockedCompareExchange(&b->sequence,0,0)&~1L;
    if(base>=0x7ffffffc) base=0;
    InterlockedExchange(&b->sequence,base+1);
    std::memcpy(&b->data,&s,sizeof(s));
    InterlockedExchange(&b->sequence,base+2);
}
inline bool snapshot(VPShellHeader* h,uint32_t pid,uint32_t grid,Snapshot& s) {
    if(!h || !grid || !pid) return false;
    Block* b=block(h);
    const LONG seq=InterlockedCompareExchange(&b->sequence,0,0);
    if(!seq || (seq&1)) return false;
    std::memcpy(&s,&b->data,sizeof(s));
    return seq==InterlockedCompareExchange(&b->sequence,0,0) &&
           s.magic==0x32565247u && s.grid==grid && s.server==pid &&
           s.client==GetCurrentProcessId() && s.client==h->clientPid &&
           GetTickCount()-s.tick<=250 && s.count<=capacity;
}
}
