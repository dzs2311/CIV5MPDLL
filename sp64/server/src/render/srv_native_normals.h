#pragma once
#include "unit_detail_wire.h"
#include "c5r/normal_maps.h"
#include "c5r/landmarks/tap.h"
#include "c5r/gamefs/gamefiles.h"
#include "c5r/gamefs/dds.h"
#include "c5models/art.h"
#include <future>
#include <chrono>
#include <cstring>

namespace srvrender {
namespace native_maps {
using namespace native_detail;
struct Pack {
    std::vector<Entry> entries;
    std::vector<uint8_t> pixels;
};

// Run outside the render thread. Reuse exactly the model tap's texture identity,
// including the game's BGRA swizzle. Never publish paths or executable code.
inline Pack collect(std::wstring path, std::wstring install, std::vector<std::wstring> roots) {
    Pack result;
    c5m::SqliteTables db;
    c5m::Error err;
    if (!db.open(c5r::gamefs::toUtf8(path),&err)) return result;
    c5r::NormalMaps registry;
    registry.load(db);
    c5r::gamefs::GameFiles files;
    c5r::gamefs::GameFiles::Options opts;
    opts.extraLooseRoots=std::move(roots);
    if (!files.open(install,opts).ok()) return result;
    const std::string suffix="_sp64_normal.dds";
    for (const auto& name:files.names()) {
        if(name.size()<=suffix.size() || name.compare(name.size()-suffix.size(),suffix.size(),suffix)) continue;
        const auto diffuse=name.substr(0,name.size()-suffix.size())+".dds";
        if(!registry.entries().count(diffuse)) registry.bind(diffuse,name);
    }
    c5r::landmarks::ModelLibrary lib;
    c5r::landmarks::WireIndex index(lib,files);
    for(const auto& kv:registry.entries()) {
        if(!kv.second.strength || result.entries.size()>=MaxMaps) continue;
        Entry e={};
        e.diffuse=index.textureId(kv.first);
        if(!e.diffuse) continue;
        std::vector<uint8_t> bytes;
        c5r::gamefs::DdsImage img;
        if(!files.read(kv.second.file,bytes).ok() || !c5r::gamefs::parseDds(bytes.data(),bytes.size(),img).ok() ||
           img.arraySize!=1 || img.depth!=1 || !img.mipLevels || img.mipLevels>MaxLevels ||
           img.subresources.size()!=img.mipLevels) continue;
        e.width=img.width; e.height=img.height; e.format=img.format; e.levels=img.mipLevels;
        e.strength=kv.second.strength; e.green=kv.second.greenSign;
        const size_t before=result.pixels.size();
        unsigned i=0;
        for(const auto& sr:img.subresources) {
            const size_t off=sizeof(Header)+result.pixels.size();
            if(sr.size>MaxBytes-off) break;
            e.offset[i]=static_cast<uint32_t>(off);
            e.pitch[i++]=sr.rowPitch;
            result.pixels.insert(result.pixels.end(),img.pixels()+sr.offset,img.pixels()+sr.offset+sr.size);
        }
        if(i==e.levels) result.entries.push_back(e);
        else result.pixels.resize(before);
    }
    return result;
}

struct Publisher {
    HANDLE mapping=nullptr;
    Header* view=nullptr;
    std::future<Pack> work;
    uint32_t generation=0;
    std::wstring database;
    ULONGLONG next=0;
    ~Publisher() {
        if(view) UnmapViewOfFile(view);
        if(mapping) CloseHandle(mapping);
    }
    void publish(const Pack& pack) {
        if(!view && pack.entries.empty()) return;
        if(!mapping) {
            wchar_t name[96];
            _snwprintf_s(name,_TRUNCATE,Mapping,GetCurrentProcessId());
            mapping=CreateFileMappingW(INVALID_HANDLE_VALUE,nullptr,PAGE_READWRITE,0,MaxBytes,name);
            if(!mapping || GetLastError()==ERROR_ALREADY_EXISTS) {
                if(mapping) CloseHandle(mapping);
                mapping=nullptr;
                return;
            }
        }
        if(!view) view=static_cast<Header*>(MapViewOfFile(mapping,FILE_MAP_WRITE,0,0,MaxBytes));
        if(!view) return;
        InterlockedIncrement(&view->version);
        view->count=static_cast<uint32_t>(pack.entries.size());
        view->used=static_cast<uint32_t>(sizeof(Header)+pack.pixels.size());
        if(view->count) {
            std::memcpy(view->maps,pack.entries.data(),pack.entries.size()*sizeof(Entry));
            std::memcpy(view+1,pack.pixels.data(),pack.pixels.size());
        }
        InterlockedIncrement(&view->version);
    }
    void poll(const std::wstring& install) {
        const auto now=GetTickCount64();
        if(now<next || install.empty()) return;
        next=now+250;
        std::wstring db;
        uint32_t gen=0;
        const bool ready=SrvFeed::GetUnitDatabase(db,gen);
        if(work.valid()) {
            if(work.wait_for(std::chrono::seconds(0))!=std::future_status::ready) return;
            auto pack=work.get();
            if(ready && gen==generation && db==database) publish(pack);
        }
        if(!ready || (gen==generation && db==database)) return;
        publish(Pack{});
        database=db; generation=gen;
        work=std::async(std::launch::async,collect,db,install,ModFolders());
    }
};
}
}
