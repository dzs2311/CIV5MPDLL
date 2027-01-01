#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>
#include <cstdio>
#include <cassert>
#include <cmath>
using Microsoft::WRL::ComPtr;
#define OK(x) { HRESULT hr=(x);if(FAILED(hr)){printf("failed %d %lx\n",__LINE__,hr);return 1;} }
int main(){
ComPtr<ID3D11Device>d; ComPtr<ID3D11DeviceContext> c;
OK(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,0,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c))
const char *p=
#include "../../render/src/landmarks/aqueduct.hlsl.inc"
;
const char *river=
#include "../src/render/sunlit/current.hlsl.inc"
;
ComPtr<ID3DBlob> rvs,rps;
OK(D3DCompile(river,strlen(river),0,0,0,"vs","vs_5_0",0,0,&rvs,0))
OK(D3DCompile(river,strlen(river),0,0,0,"ps","ps_5_0",0,0,&rps,0))
const char *v=R"(
struct Out {float4 pos:SV_Position;float4 tex:TEXCOORD0;float3 light:TEXCOORD1;float2 t2:TEXCOORD2;float2 t3:TEXCOORD3;float3 normal:NORMAL;};
cbuffer test:register(b0){float4 range;};
Out main(uint i:SV_VertexID) {
Out o=(Out)0;float2 uv=float2((i<<1)&2,i&2);o.pos=float4(uv*float2(2,-2)+float2(-1,1),0,1);
o.tex.xy=range.xy+uv*range.zw;return o;}
)";
ComPtr<ID3DBlob> vs,ps;
OK(D3DCompile(v,strlen(v),0,0,0,"main","vs_5_0",0,0,&vs,0))
OK(D3DCompile(p,strlen(p),0,0,0,"main","ps_5_0",0,0,&ps,0))
ComPtr<ID3D11VertexShader> vert;ComPtr<ID3D11PixelShader> frag;
OK(d->CreateVertexShader(vs->GetBufferPointer(),vs->GetBufferSize(),0,&vert))
OK(d->CreatePixelShader(ps->GetBufferPointer(),ps->GetBufferSize(),0,&frag))
c->VSSetShader(vert.Get(),0,0);c->PSSetShader(frag.Get(),0,0);
D3D11_TEXTURE2D_DESC desc={256,96,1,1,DXGI_FORMAT_R8G8B8A8_UNORM_SRGB,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET};
ComPtr<ID3D11Texture2D> t,r;
OK(d->CreateTexture2D(&desc,nullptr,&t))
desc.Usage=D3D11_USAGE_STAGING;desc.BindFlags=0;desc.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
OK(d->CreateTexture2D(&desc,nullptr,&r))
ComPtr<ID3D11RenderTargetView> rt;
OK(d->CreateRenderTargetView(t.Get(),0,&rt))
c->OMSetRenderTargets(1,rt.GetAddressOf(),nullptr);
D3D11_VIEWPORT vp={0,0,256,96,0,1};c->RSSetViewports(1,&vp);
D3D11_BUFFER_DESC cb={96,D3D11_USAGE_DEFAULT,D3D11_BIND_CONSTANT_BUFFER};
ComPtr<ID3D11Buffer> style,coords;
OK(d->CreateBuffer(&cb,0,&style))
cb.ByteWidth=16;
OK(d->CreateBuffer(&cb,0,&coords))
c->PSSetConstantBuffers(12,1,style.GetAddressOf());c->VSSetConstantBuffers(0,1,coords.GetAddressOf());
c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
float areas[5][4]={{0,0,1,1},{.512f,.762f,.137f,.225f},{.666f,.762f,.071f,.225f},{1.72f,-.14f,.56f,.22f},{0,0,1,1}};
unsigned char last[96][256]={};
D3D11_TEXTURE2D_DESC wd={32,32,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_IMMUTABLE,D3D11_BIND_SHADER_RESOURCE};
unsigned data[1024];
for(unsigned i=0;i<1024;i++) data[i]=i*1723491u;
D3D11_SUBRESOURCE_DATA init={data,128,0};
ComPtr<ID3D11Texture2D> wave;ComPtr<ID3D11ShaderResourceView> srv;
OK(d->CreateTexture2D(&wd,&init,&wave))
OK(d->CreateShaderResourceView(wave.Get(),nullptr,&srv))
ID3D11ShaderResourceView* waves[]={srv.Get(),srv.Get()};
c->PSSetShaderResources(12,2,waves);
D3D11_SAMPLER_DESC sd={};sd.Filter=D3D11_FILTER_MIN_MAG_MIP_LINEAR;
sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;sd.MaxLOD=32;
ComPtr<ID3D11SamplerState> sampler;
OK(d->CreateSamplerState(&sd,&sampler))
c->PSSetSamplers(0,1,sampler.GetAddressOf());
for(int bound=0;bound<2;bound++)for(int k=0;k<5;k++)for(int sun=0;sun<2;sun++)for(int tick=0;tick<2;tick++){
float param[]={tick*.52f,float(sun),k==4?-1.f:float(k==0),float(bound),
               0,0,2.f/256,-2.f/96,16,0,0,0,0,6,0,0,0,0,1,0,113,41,0,1};
c->UpdateSubresource(style.Get(),0,0,param,0,0);
c->UpdateSubresource(coords.Get(),0,0,areas[k],0,0);
c->Draw(3,0);c->CopyResource(r.Get(),t.Get());D3D11_MAPPED_SUBRESOURCE m;
OK(c->Map(r.Get(),0,D3D11_MAP_READ,0,&m))
int sum=0,change=0,bright=0;
for(int j=0;j<96;j++)for(int i=0;i<256;i++){
auto a=((unsigned char*)m.pData)[j*m.RowPitch+4*i+1];sum+=a;change+=abs(a-last[j][i]);last[j][i]=a;
if(a>=200)++bright;
}
c->Unmap(r.Get(),0);
printf("%d %d %d mean %.2f delta %.2f bright %d\n",k,sun,tick,sum/24576.,change/24576.,bright);
if(sum<24576*40 || (tick && change<24576))return 2;
// Keep channels and pools below the washed-out sRGB green levels in both modes.
if((k==0 || k==1 || k==4) && sum>24576*175)return 3;
}
}
