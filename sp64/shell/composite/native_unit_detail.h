#pragma once
#include "unit_detail_wire.h"
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <vector>
#include <cmath>

namespace native_detail {
using Microsoft::WRL::ComPtr;
struct Material {
    uint64_t diffuse;
    ComPtr<ID3D11ShaderResourceView> srv;
    ComPtr<ID3D11Buffer> cb;
};
struct Pipeline {
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> depth;
    std::vector<Material> materials;
    bool init(ID3D11Device* dev) {
        static const char shader[]=
#include "../../render/include/c5r/normal_detail.hlsl.inc"
        ;
        const D3D_SHADER_MACRO macros[]={{"UNIT_UV","1"},{"NATIVE_UNIT","1"},{nullptr,nullptr}};
        HMODULE compiler=LoadLibraryExW(L"d3dcompiler_47.dll",nullptr,LOAD_LIBRARY_SEARCH_SYSTEM32);
        if(!compiler) return false;
        const auto address=GetProcAddress(compiler,"D3DCompile");
        decltype(&D3DCompile) compile=nullptr;
        memcpy(&compile,&address,sizeof(compile));
        ID3DBlob* blob=nullptr;
        const bool ok=compile && SUCCEEDED(compile(shader,sizeof(shader)-1,"unit_detail",macros,nullptr,
            "main","ps_4_0",0,0,&blob,nullptr)) &&
            SUCCEEDED(dev->CreatePixelShader(blob->GetBufferPointer(),blob->GetBufferSize(),nullptr,&ps));
        if(blob) blob->Release();
        FreeLibrary(compiler);
        if(!ok) return false;
        D3D11_BLEND_DESC bd={};
        auto& rt=bd.RenderTarget[0];
        rt.BlendEnable=TRUE;
        rt.SrcBlend=D3D11_BLEND_DEST_COLOR;
        rt.DestBlend=D3D11_BLEND_SRC_COLOR;
        rt.BlendOp=rt.BlendOpAlpha=D3D11_BLEND_OP_ADD;
        rt.SrcBlendAlpha=D3D11_BLEND_ZERO;
        rt.DestBlendAlpha=D3D11_BLEND_ONE;
        rt.RenderTargetWriteMask=7;
        D3D11_DEPTH_STENCIL_DESC ds={};
        ds.DepthEnable=TRUE;
        ds.DepthFunc=D3D11_COMPARISON_EQUAL;
        return SUCCEEDED(dev->CreateBlendState(&bd,&blend)) && SUCCEEDED(dev->CreateDepthStencilState(&ds,&depth));
    }
    bool add(ID3D11Device* dev,const Header* data,const Entry e) {
        if(!e.diffuse || !e.width || !e.height || e.width>8192 || e.height>8192 ||
           !e.levels || e.levels>MaxLevels || !(e.strength>0 && e.strength<=2) ||
           (e.green!=1 && e.green!=-1)) return false;
        DXGI_FORMAT format=static_cast<DXGI_FORMAT>(e.format);
        unsigned block=1, bytes=4;
        switch(format) {
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: case DXGI_FORMAT_R8G8B8A8_UNORM: format=DXGI_FORMAT_R8G8B8A8_UNORM; break;
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: case DXGI_FORMAT_B8G8R8A8_UNORM: format=DXGI_FORMAT_B8G8R8A8_UNORM; break;
        case DXGI_FORMAT_R8G8_UNORM: bytes=2; break;
        case DXGI_FORMAT_BC1_UNORM_SRGB: case DXGI_FORMAT_BC1_UNORM: format=DXGI_FORMAT_BC1_UNORM; block=4; bytes=8; break;
        case DXGI_FORMAT_BC3_UNORM_SRGB: case DXGI_FORMAT_BC3_UNORM: format=DXGI_FORMAT_BC3_UNORM; block=4; bytes=16; break;
        case DXGI_FORMAT_BC5_UNORM: block=4; bytes=16; break;
        default: return false;
        }
        D3D11_SUBRESOURCE_DATA levels[MaxLevels]={};
        for(unsigned i=0;i<e.levels;++i) {
            unsigned w=e.width>>i,h=e.height>>i;
            if(!w) w=1;
            if(!h) h=1;
            if(e.pitch[i]<((w+block-1)/block)*bytes || e.offset[i]<sizeof(Header) ||
               e.offset[i]>=MaxBytes || (h+block-1)/block>(MaxBytes-e.offset[i])/e.pitch[i]) return false;
            levels[i].pSysMem=reinterpret_cast<const unsigned char*>(data)+e.offset[i];
            levels[i].SysMemPitch=e.pitch[i];
        }
        D3D11_TEXTURE2D_DESC desc={e.width,e.height,e.levels,1,format,{1,0},D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE,0,0};
        ComPtr<ID3D11Texture2D> tex;
        Material m;
        m.diffuse=e.diffuse;
        float constants[24]={};
        constants[20]=e.strength;
        constants[21]=e.green;
        D3D11_SUBRESOURCE_DATA init={constants,0,0};
        D3D11_BUFFER_DESC bd={sizeof(constants),D3D11_USAGE_IMMUTABLE,D3D11_BIND_CONSTANT_BUFFER,0,0,0};
        if(FAILED(dev->CreateTexture2D(&desc,levels,&tex)) ||
           FAILED(dev->CreateShaderResourceView(tex.Get(),nullptr,&m.srv)) ||
           FAILED(dev->CreateBuffer(&bd,&init,&m.cb))) return false;
        materials.push_back(m);
        return true;
    }
    template<class Draw> void apply(ID3D11DeviceContext* c,const Material& m,Draw draw) const {
        ComPtr<ID3D11DepthStencilView> dsv;
        c->OMGetRenderTargets(0,nullptr,&dsv);
        if(!dsv) return;
        ComPtr<ID3D11PixelShader> oldPS;
        ComPtr<ID3D11BlendState> oldBlend;
        ComPtr<ID3D11DepthStencilState> oldDepth;
        ComPtr<ID3D11Buffer> oldCB;
        ComPtr<ID3D11ShaderResourceView> oldSRV;
        UINT mask=0,ref=0;
        float factor[4]={};
        c->PSGetShader(&oldPS,nullptr,nullptr);
        c->PSGetConstantBuffers(11,1,&oldCB);
        c->PSGetShaderResources(15,1,&oldSRV);
        c->OMGetBlendState(&oldBlend,factor,&mask);
        c->OMGetDepthStencilState(&oldDepth,&ref);
        c->PSSetConstantBuffers(11,1,m.cb.GetAddressOf());
        c->PSSetShaderResources(15,1,m.srv.GetAddressOf());
        c->PSSetShader(ps.Get(),nullptr,0);
        c->OMSetBlendState(blend.Get(),nullptr,mask);
        c->OMSetDepthStencilState(depth.Get(),0);
        draw();
        c->OMSetDepthStencilState(oldDepth.Get(),ref);
        c->OMSetBlendState(oldBlend.Get(),factor,mask);
        c->PSSetShader(oldPS.Get(),nullptr,0);
        c->PSSetShaderResources(15,1,oldSRV.GetAddressOf());
        c->PSSetConstantBuffers(11,1,oldCB.GetAddressOf());
    }
};
}
