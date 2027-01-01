#pragma once
#include "state.h"
#include "c5r/water/water.h"
#include <cstring>
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace sunlit {
struct Current {
    Microsoft::WRL::ComPtr<ID3D11VertexShader> vs;
    Microsoft::WRL::ComPtr<ID3D11PixelShader> ps;
    Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depth;
    Microsoft::WRL::ComPtr<ID3D11Buffer> clock, vertices, canalClock, sites;
    struct SiteData { float info[4], rows[128][4]; };
    c5r::water::RiverLayer layer{};
    std::string error;

    bool init(ID3D11Device* dev) {
        static const char source[] =
#include "current.hlsl.inc"
        ;
        auto compile=[&](const char* entry,const char* profile,Microsoft::WRL::ComPtr<ID3DBlob>& code){
            Microsoft::WRL::ComPtr<ID3DBlob> log;
            if(SUCCEEDED(D3DCompile(source,sizeof(source)-1,"Current",nullptr,nullptr,entry,profile,
                                    D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&log))) return true;
            error=log ? static_cast<const char*>(log->GetBufferPointer()) : "river shader";
            return false;
        };
        Microsoft::WRL::ComPtr<ID3DBlob> v,p;
        if(!compile("vs","vs_5_0",v)||!compile("ps","ps_5_0",p)) return false;
        error="river states";
        D3D11_BUFFER_DESC d={16,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
        D3D11_DEPTH_STENCIL_DESC ds={};
        ds.DepthEnable=TRUE;
        ds.DepthWriteMask=D3D11_DEPTH_WRITE_MASK_ZERO;
        ds.DepthFunc=D3D11_COMPARISON_LESS_EQUAL;
        bool ready=SUCCEEDED(dev->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs)) &&
               SUCCEEDED(dev->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps)) &&
               SUCCEEDED(dev->CreateDepthStencilState(&ds,&depth)) &&
               SUCCEEDED(dev->CreateBuffer(&d,nullptr,&clock)) && SUCCEEDED(dev->CreateBuffer(&d,nullptr,&canalClock));
        d.ByteWidth=sizeof(SiteData);
        if(ready) ready=SUCCEEDED(dev->CreateBuffer(&d,nullptr,&sites));
        if(ready) layer={vs.Get(),ps.Get(),depth.Get(),clock.Get(),nullptr,0};
        return ready;
    }

    // The unified mesh also carries thin rivers, junction patches and canals.
    // Take only whole triangles belonging to the same generated main stem.
    bool upload(ID3D11Device* dev,const c5r::water::Mesh& mesh,bool thin=false) {
        // Classify by triangle. Weld fans and split tip vertices are outside
        // both original ranges. The canal uses its own indexed draw and mask.
        const auto& ranges=mesh.stems;
        error=thin?"no stream":"no main stem";
        if(mesh.stride!=32 || mesh.indexFormat!=DXGI_FORMAT_R32_UINT || (!thin && ranges.empty())) return false;
        std::vector<size_t> owner(mesh.vb.size()/32,0);
        for(size_t k=0;k<ranges.size();++k) {
            const auto& span=ranges[k];
            if(span.end>owner.size() || span.begin>span.end) return false;
            for(size_t i=span.begin;i<span.end;++i) owner[i]=k+1;
        }
        // A split inside a trunk must use the same material on both faces.
        // Keep mixed fan edges and feeder-only edges in the stream pass.
        for(const auto& edge:mesh.splitEdges) {
            if(edge.vertex>=owner.size() || edge.a>=owner.size() || edge.b>=owner.size()) return false;
            if(owner[edge.a]==owner[edge.b]) owner[edge.vertex]=owner[edge.a];
        }
        std::vector<uint8_t> data;
        const size_t end=mesh.canalLast && !mesh.draws.empty()
            ? size_t(mesh.draws.back().startIndex)*4 : mesh.ib.size();
        if(end>mesh.ib.size() || end%12) return false;
        std::vector<unsigned> feeders;
        std::vector<unsigned char> rings(thin?owner.size():0,3);
        for(size_t i=0;i+12<=end;i+=12) {
            uint32_t tri[3];
            memcpy(tri,mesh.ib.data()+i,12);
            if(tri[0]>=owner.size()||tri[1]>=owner.size()||tri[2]>=owner.size()) return false;
            const size_t stem=owner[tri[0]];
            const auto& cut=mesh.clippedStemIndices;
            const bool clipped= i/4>=cut.begin && i/4+3<=cut.end;
            const bool main=clipped || (stem && stem==owner[tri[1]] && stem==owner[tri[2]]);
            if(thin && main) for(auto index:tri) rings[index]=0;
            if(main==thin) continue;
            for(auto index:tri){
                if(thin) feeders.push_back(index);
                const auto* a=mesh.vb.data()+size_t(index)*32;
                data.insert(data.end(),a,a+32);
            }
        }
        // Carry the trunk material across the shared fan, then fade upstream.
        // Only the private stream overlay reuses TEXCOORD0.x; stock UVs stay intact.
        if(thin) {
            for(unsigned ring=0;ring<2;++ring)
                for(size_t i=0;i<feeders.size();i+=3) {
                    const auto* t=feeders.data()+i;
                    if(rings[t[0]]!=ring && rings[t[1]]!=ring && rings[t[2]]!=ring) continue;
                    for(int k=0;k<3;++k) if(rings[t[k]]>ring+1) rings[t[k]]=ring+1;
                }
            for(size_t i=0;i<feeders.size();++i) {
                float stream=rings[feeders[i]]/3.f;
                memcpy(data.data()+i*32+12,&stream,sizeof stream);
            }
        }
        if(data.empty() || data.size()>UINT32_MAX) return false;
        error="river vertices";
        D3D11_BUFFER_DESC d={UINT(data.size()),D3D11_USAGE_IMMUTABLE,D3D11_BIND_VERTEX_BUFFER,0,0,0};
        D3D11_SUBRESOURCE_DATA src={data.data(),0,0};
        if(FAILED(dev->CreateBuffer(&d,&src,vertices.ReleaseAndGetAddressOf()))) return false;
        layer={vs.Get(),ps.Get(),depth.Get(),clock.Get(),vertices.Get(),UINT(data.size()/32)};
        return true;
    }
};
}
