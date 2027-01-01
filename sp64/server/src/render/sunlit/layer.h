#pragma once
#include "state.h"
#include "basins.h"
#include "estuaries.h"
#include "c5r/gamefs/fpk.h"
#include "c5r/water/water.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace sunlit {
using Microsoft::WRL::ComPtr;
using Grid = c5r::heightfield::HeightGrid;

struct Layer {
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11Buffer> cb;
    ComPtr<ID3D11ShaderResourceView> map, rock, sand, jets;
    ComPtr<ID3D11SamplerState> edge, repeat;
    c5r::water::OceanLayer bindings{};
    float frame[16]{};
    std::string error;

    bool material(ID3D11Device* dev, c5r::gamefs::FpkArchive& art, const char* name,
                  ComPtr<ID3D11ShaderResourceView>& result) {
        const int index=art.find(name);
        if(index<0) return false;
        size_t bytes=0;
        auto data=art.view(index,&bytes);
        if(!data || bytes<128 || memcmp(data+84,"DXT5",4)) return false;
        UINT dim=0, h=0;
        memcpy(&dim,data+16,4);
        memcpy(&h,data+12,4);
        if((dim!=512 && dim!=1024) || dim!=h) return false;
        std::vector<D3D11_SUBRESOURCE_DATA> levels;
        size_t offset=128;
        for(UINT size=dim;size>=4 && offset+size*size<=bytes;size/=2) {
            levels.push_back({data+offset,size*4,0});
            offset+=size*size;
        }
        if(levels.empty()) return false;
        D3D11_TEXTURE2D_DESC desc={dim,dim,UINT(levels.size()),1,DXGI_FORMAT_BC3_UNORM_SRGB,
            {1,0},D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
        ComPtr<ID3D11Texture2D> tex;
        return SUCCEEDED(dev->CreateTexture2D(&desc,levels.data(),&tex)) &&
               SUCCEEDED(dev->CreateShaderResourceView(tex.Get(),nullptr,&result));
    }

    bool init(ID3D11Device* dev,const std::wstring& dir) {
        static const char source[] =
#include "water.hlsl.inc"
        ;
        auto compile=[&](const char* entry,const char* profile,ComPtr<ID3DBlob>& code){
            ComPtr<ID3DBlob> errors;
            if(SUCCEEDED(D3DCompile(source,sizeof(source)-1,"Sunlit",nullptr,nullptr,entry,profile,
                                    D3DCOMPILE_ENABLE_STRICTNESS,0,&code,&errors))) return true;
            error=errors ? static_cast<const char*>(errors->GetBufferPointer()) : "shader compile";
            return false;
        };
        ComPtr<ID3DBlob> v,p;
        if(!compile("vs","vs_5_0",v)||!compile("ps","ps_5_0",p)) return false;
        error="shader or constant buffer";
        D3D11_BUFFER_DESC d={sizeof(frame),D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
        if(FAILED(dev->CreateVertexShader(v->GetBufferPointer(),v->GetBufferSize(),nullptr,&vs))||
           FAILED(dev->CreatePixelShader(p->GetBufferPointer(),p->GetBufferSize(),nullptr,&ps))||
           FAILED(dev->CreateBuffer(&d,nullptr,&cb))) return false;
        error="sampler";
        D3D11_SAMPLER_DESC sm={};
        sm.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
        sm.MaxLOD=D3D11_FLOAT32_MAX;
        sm.ComparisonFunc=D3D11_COMPARISON_NEVER;
        sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
        if(FAILED(dev->CreateSamplerState(&sm,&repeat))) return false;
        sm.AddressU=sm.AddressV=sm.AddressW=D3D11_TEXTURE_ADDRESS_CLAMP;
        if(FAILED(dev->CreateSamplerState(&sm,&edge))) return false;
        error="terrain materials";
        c5r::gamefs::FpkArchive art;
        return art.open(dir+LR"(\Resource\DX9\TerrainTextures.fpk)").ok() &&
            material(dev,art,"euro_mountain_base_d.dds",rock) && material(dev,art,"euro_coast_d.dds",sand);
    }

    // Downsample the current live grid and bake a two-pass shoreline distance.
    // R8 is the high byte used by the lab, G8 covers 0..160 world units.
    bool bake(ID3D11Device* dev,const Grid& g,const c5r::water::Mesh* water=nullptr) {
        error="shore map";
        constexpr int step=4;
        const int w=int(g.samplesX)/step,h=int(g.samplesY)/step;
        if(w<2||h<2||g.h.size()!=size_t(g.samplesX)*g.samplesY) return false;
        const float dx=step*g.sx,dy=step*g.sy,diag=std::sqrt(dx*dx+dy*dy);
        std::vector<float> dist(size_t(w)*h);
        std::vector<unsigned char> data(4*dist.size());
        for(int y=0;y<h;++y) for(int x=0;x<w;++x){
            int i=y*w+x;
            data[4*i]=static_cast<unsigned char>(g.h[g.index(x*step,y*step)]>>8);
            dist[i]=data[4*i]*g.sz>=g.waterZ ? 0.f : 160.f;
        }
        for(int dir : {1,-1}) for(int row=0;row<h;++row){
            const int y=dir>0?row:h-1-row;
            for(int col=0;col<w;++col){
                const int x=dir>0?col:w-1-col,i=y*w+x,j=i-dir*w;
                float& v=dist[i];
                if(col) v=(std::min)(v,dist[i-dir]+dx);
                if(row){
                    v=(std::min)(v,dist[j]+dy);
                    if(x>0) v=(std::min)(v,dist[j-1]+diag);
                    if(x+1<w) v=(std::min)(v,dist[j+1]+diag);
                }
            }
            if(g.wrapX) for(int k=0;k<w && k*dx<160.f;++k){
                int i=y*w+(dir>0?k:w-1-k);
                int prev=k?i-dir:i+dir*(w-1);
                dist[i]=(std::min)(dist[i],dist[prev]+dx);
            }
        }
        for(size_t i=0;i<dist.size();++i) data[4*i+1]=static_cast<unsigned char>(dist[i]*(255.f/160.f)+.5f);
        if(water) stamp(data,w,h,dx,dy,g,*water);
        D3D11_TEXTURE2D_DESC desc={UINT(w),UINT(h),1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},
            D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
        D3D11_SUBRESOURCE_DATA bytes={data.data(),UINT(w*4),0};
        ComPtr<ID3D11Texture2D> tex;
        if(FAILED(dev->CreateTexture2D(&desc,&bytes,&tex))||
           FAILED(dev->CreateShaderResourceView(tex.Get(),nullptr,map.ReleaseAndGetAddressOf()))) return false;
        jets.Reset();
        if(water && (!water->thin.empty() || water->canalLast)){
            auto jet=estuaries(g,*water,w,h);
            bytes.pSysMem=jet.data();
            if(SUCCEEDED(dev->CreateTexture2D(&desc,&bytes,tex.ReleaseAndGetAddressOf())))
                dev->CreateShaderResourceView(tex.Get(),nullptr,jets.GetAddressOf());
        }
        frame[12]=g.waterZ;
        frame[0]=g.ox;frame[1]=g.oy;frame[2]=1.f/(dx*w);frame[3]=1.f/(dy*h);
        frame[5]=.5f/w;frame[6]=.5f/h;frame[7]=255.f*g.sz;
        bindings={vs.Get(),ps.Get(),cb.Get(),{map.Get(),rock.Get(),sand.Get()},{edge.Get(),repeat.Get()}};
        return true;
    }
};
}
