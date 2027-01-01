#include "c5r/normal_maps.h"
#include "c5r/gamefs/dds.h"
#include <DirectXMath.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstring>
#include <sstream>
#include <locale>
#include "c5models/art.h"

namespace c5r {
using Microsoft::WRL::ComPtr;
void NormalMaps::load(c5m::TableSource& db) {
    bindings_.clear();
    std::vector<c5m::DbRow> rows;
    c5m::Error err;
    if (!db.rows("SP64_ModelMaterials", {"DiffuseTexture","NormalTexture","NormalStrength","FlipGreen"}, rows, &err))
        return;
    for (const auto& row : rows) {
        if (row.size()!=4 || row[0].null || row[1].null) continue;
        float strength=1;
        if (!row[2].null) {
            std::istringstream in(row[2].text);
            in.imbue(std::locale::classic());
            if (!(in>>strength) || !in.eof() || !std::isfinite(strength)) continue;
        }
        bind(c5m::basename_lower(row[0].text),c5m::basename_lower(row[1].text),strength,
             row[3].text=="1" ? -1.f : 1.f);
    }
}
namespace {
struct Constants {
    DirectX::XMFLOAT4X4 inverse;
    float viewport[4], params[4];
};
const char shader[]=R"(
cbuffer Detail : register(b11) {
    row_major float4x4 inverseVP;
    float4 viewport, params;
};
Texture2D detail : register(t15);
SamplerState wrapSampler : register(s0);
#ifdef UNIT_UV
float4 main(float4 pos:SV_Position, float4 tex:TEXCOORD0, float4 second:TEXCOORD1):SV_Target {
    float2 uv=float2(tex.w,second.w);
#else
float4 main(float4 pos:SV_Position, float4 tex:TEXCOORD0):SV_Target {
    float2 uv=tex.xy;
#endif
    float2 ndc=(pos.xy-viewport.xy)*viewport.zw+float2(-1,1);
    float4 h=mul(float4(ndc,pos.z*params.z+params.w,1),inverseVP);
    float3 p=h.xyz/h.w;
    float3 dx=ddx(p), dy=ddy(p);
    float2 u=ddx(uv), v=ddy(uv);
    float det=u.x*v.y-u.y*v.x;
    float2 xy=detail.Sample(wrapSampler,uv).rg*2-1;
    // TBN from the deformed surface, including mirrored UV islands.
    float3 t=dx*v.y-dy*u.y, b=dy*u.x-dx*v.x;
    float3 face=cross(dy,dx);
    if(abs(det)<1e-12 || dot(face,face)<1e-20 || dot(t,t)<1e-20 || dot(b,b)<1e-20)
        return 1;
    float3 n=normalize(face);
    t=normalize(t)*sign(det);
    b=normalize(cross(n,t))*sign(dot(cross(n,t),b)*det);
    xy*=float2(params.x,params.x*params.y);
    float3 perturbed=normalize(t*xy.x+b*xy.y+n*sqrt(max(.001,1-dot(xy,xy))));
    float3 light=normalize(float3(-.45,.4,.8));
    float delta=saturate(dot(perturbed,light))-saturate(dot(n,light));
    // A flat normal must leave the stock lighting and team colour untouched.
    return float4((.5+clamp(.275*delta,-.16,.16)).xxx,1);
}
)";
}
struct NormalPass::State {
    ComPtr<ID3D11PixelShader> ps;
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> depth;
    ComPtr<ID3D11Buffer> cb;
    std::map<std::string,ComPtr<ID3D11ShaderResourceView>> textures;
    State(ID3D11Device* dev, NormalUV layout) {
        const D3D_SHADER_MACRO unit[]={{"UNIT_UV","1"},{nullptr,nullptr}};
        ComPtr<ID3DBlob> code;
        if(FAILED(D3DCompile(shader,sizeof(shader)-1,"normal_maps",layout==NormalUV::Unit ? unit : nullptr,nullptr,"main","ps_4_0",0,0,&code,nullptr))) return;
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
        D3D11_BUFFER_DESC buf={};
        buf.ByteWidth=sizeof(Constants);
        buf.BindFlags=D3D11_BIND_CONSTANT_BUFFER;
        buf.Usage=D3D11_USAGE_DYNAMIC;
        buf.CPUAccessFlags=D3D11_CPU_ACCESS_WRITE;
        if(FAILED(dev->CreateBlendState(&bd,&blend)) || FAILED(dev->CreateDepthStencilState(&ds,&depth)) ||
           FAILED(dev->CreateBuffer(&buf,nullptr,&cb))) return;
        dev->CreatePixelShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&ps);
    }
};
NormalPass::NormalPass(NormalUV layout) : layout_(layout) {}
NormalPass::~NormalPass()=default;
void NormalPass::reset() { state_.reset(); }
void NormalPass::draw(ID3D11DeviceContext* ctx,const NormalMap& map,const D3D11_VIEWPORT& vp,
                      const void* matrix,UINT indices,UINT instances,UINT start,INT base,
                      ID3D11PixelShader* ps,ID3D11BlendState* blend,ID3D11DepthStencilState* depth) {
    if(!matrix || !map.strength || vp.Width<=0 || vp.Height<=0 || vp.MaxDepth<=vp.MinDepth) return;
    ComPtr<ID3D11Device> dev;
    ctx->GetDevice(&dev);
    if(!state_) state_.reset(new State(dev.Get(),layout_));
    auto& s=*state_;
    if(!s.ps) return;
    auto cached=s.textures.find(map.file);
    const bool first=cached==s.textures.end();
    auto& srv=first ? s.textures[map.file] : cached->second;
    if(first) {
        gamefs::DdsImage img;
        if(!gamefs::parseDds(map.bytes.data(),map.bytes.size(),img).ok() || img.arraySize!=1 || img.depth!=1) return;
        switch(img.format) {
        case DXGI_FORMAT_BC1_UNORM_SRGB: img.format=DXGI_FORMAT_BC1_UNORM; break;
        case DXGI_FORMAT_BC3_UNORM_SRGB: img.format=DXGI_FORMAT_BC3_UNORM; break;
        case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB: img.format=DXGI_FORMAT_R8G8B8A8_UNORM; break;
        case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB: img.format=DXGI_FORMAT_B8G8R8A8_UNORM; break;
        case DXGI_FORMAT_BC5_UNORM: case DXGI_FORMAT_BC1_UNORM: case DXGI_FORMAT_BC3_UNORM:
        case DXGI_FORMAT_R8G8B8A8_UNORM: case DXGI_FORMAT_B8G8R8A8_UNORM: case DXGI_FORMAT_R8G8_UNORM: break;
        default: return;
        }
        ComPtr<ID3D11Resource> res;
        if(!gamefs::createTexture(dev.Get(),img,&res,&srv).ok()) { srv.Reset(); return; }
    }
    if(!srv) return;
    Constants data={};
    std::memcpy(&data.inverse,matrix,64);
    auto inv=DirectX::XMMatrixInverse(nullptr,DirectX::XMLoadFloat4x4(&data.inverse));
    if(DirectX::XMMatrixIsNaN(inv) || DirectX::XMMatrixIsInfinite(inv)) return;
    DirectX::XMStoreFloat4x4(&data.inverse,inv);
    data.viewport[0]=vp.TopLeftX; data.viewport[1]=vp.TopLeftY;
    data.viewport[2]=2/vp.Width; data.viewport[3]=-2/vp.Height;
    data.params[0]=map.strength; data.params[1]=map.greenSign;
    data.params[2]=1/(vp.MaxDepth-vp.MinDepth); data.params[3]=-vp.MinDepth*data.params[2];
    D3D11_MAPPED_SUBRESOURCE ms={};
    if(FAILED(ctx->Map(s.cb.Get(),0,D3D11_MAP_WRITE_DISCARD,0,&ms))) return;
    std::memcpy(ms.pData,&data,sizeof data);
    ctx->Unmap(s.cb.Get(),0);
    ctx->PSSetConstantBuffers(11,1,s.cb.GetAddressOf());
    ctx->PSSetShaderResources(15,1,srv.GetAddressOf());
    ctx->PSSetShader(s.ps.Get(),nullptr,0);
    ctx->OMSetBlendState(s.blend.Get(),nullptr,~0u);
    ctx->OMSetDepthStencilState(s.depth.Get(),0);
    ctx->DrawIndexedInstanced(indices,instances,start,base,0);
    const float zero[4]={};
    ctx->OMSetBlendState(blend,zero,~0u);
    ctx->OMSetDepthStencilState(depth,0);
    ctx->PSSetShader(ps,nullptr,0);
    ID3D11ShaderResourceView* empty=nullptr;
    ID3D11Buffer* noBuffer=nullptr;
    ctx->PSSetShaderResources(15,1,&empty);
    ctx->PSSetConstantBuffers(11,1,&noBuffer);
}
}
