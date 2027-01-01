#include "c5r/normal_maps.h"
#include "../../../shell/composite/native_unit_detail.h"
#include <wrl/client.h>
#include <d3dcompiler.h>
#include <cstring>
#include <cstdio>
#include "c5models/art.h"

using Microsoft::WRL::ComPtr;
#define CHECK(x) do { if(!(x)) { std::printf("failure at %d\n",__LINE__); return 1; } } while(0)
#define OK(x) CHECK(SUCCEEDED(x))

int main() {
    c5r::NormalMaps maps;
    int reads=0;
    auto missing=[&](const std::string&,std::vector<uint8_t>&) { ++reads; return false; };
    CHECK(!maps.resolve("stone.dds",missing) && reads==0);
    maps.bind("stone.dds","detail.dds");
    CHECK(!maps.resolve("stone.dds",missing) && !maps.resolve("stone.dds",missing) && reads==1);
    maps.bind("stone.dds","detail.dds",0);
    CHECK(!maps.resolve("stone.dds",missing) && reads==1);

    int probes=0;
    auto exists=[&](const std::string& file) { ++probes; return file=="ship_diff_sp64_normal.dds"; };
    maps.discover("ship_diff.dds",exists);
    maps.discover("ship_diff.dds",exists);
    maps.discover("stone.dds",exists);
    CHECK(probes==1);
    const auto* found=maps.resolve("ship_diff.dds",[](const std::string&,std::vector<uint8_t>& bytes) {
        bytes.push_back(1); return true;
    });
    CHECK(found && found->file=="ship_diff_sp64_normal.dds");

    struct Source : c5m::TableSource {
        bool rows(const std::string& table,const std::vector<std::string>& cols,
                  std::vector<c5m::DbRow>& out,c5m::Error*) override {
            if (table!="SP64_ModelMaterials" || cols.size()!=4) return false;
            out.push_back({{false,"Art/Ship_Diff.dds"},{false,"Ship_N.dds"},{false,"0.85"},{false,"1"}});
            return true;
        }
    } database;
    maps.load(database);
    maps.discover("ship_diff.dds",exists);
    auto* sql=maps.resolve("ship_diff.dds",[](const std::string&,std::vector<uint8_t>& bytes) {
        bytes.push_back(1); return true;
    });
    CHECK(probes==1 && sql && sql->file=="ship_n.dds" && sql->strength==.85f && sql->greenSign==-1.f);

    ComPtr<ID3D11Device> d;
    ComPtr<ID3D11DeviceContext> c;
    OK(D3D11CreateDevice(nullptr,D3D_DRIVER_TYPE_WARP,nullptr,0,nullptr,0,D3D11_SDK_VERSION,&d,nullptr,&c));
    const char source[]=R"(
    void main(uint id:SV_VertexID,out float4 pos:SV_Position,out float4 a:TEXCOORD0,out float4 b:TEXCOORD1) {
        float2 uv=float2(id==1?2:0,id==2?2:0);
        pos=float4(uv*float2(2,-2)+float2(-1,1),.5,1);
        a=float4(uv,0,1-uv.x); b=float4(pos.xyz,uv.y);
    })";
    ComPtr<ID3DBlob> code;
    OK(D3DCompile(source,sizeof(source)-1,nullptr,nullptr,nullptr,"main","vs_5_0",0,0,&code,nullptr));
    ComPtr<ID3D11VertexShader> vs;
    OK(d->CreateVertexShader(code->GetBufferPointer(),code->GetBufferSize(),nullptr,&vs));
    c->VSSetShader(vs.Get(),nullptr,0);
    const UINT idx[]={0,1,2};
    D3D11_BUFFER_DESC bd={sizeof(idx),D3D11_USAGE_DEFAULT,D3D11_BIND_INDEX_BUFFER,0,0,0};
    D3D11_SUBRESOURCE_DATA init={idx,0,0};
    ComPtr<ID3D11Buffer> ib;
    OK(d->CreateBuffer(&bd,&init,&ib));
    c->IASetIndexBuffer(ib.Get(),DXGI_FORMAT_R32_UINT,0);
    c->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    D3D11_TEXTURE2D_DESC td={8,8,1,1,DXGI_FORMAT_R8G8B8A8_UNORM,{1,0},D3D11_USAGE_DEFAULT,D3D11_BIND_RENDER_TARGET,0,0};
    ComPtr<ID3D11Texture2D> rt,depth,stage;
    OK(d->CreateTexture2D(&td,nullptr,&rt));
    ComPtr<ID3D11RenderTargetView> rtv;
    OK(d->CreateRenderTargetView(rt.Get(),nullptr,&rtv));
    td.BindFlags=0; td.Usage=D3D11_USAGE_STAGING; td.CPUAccessFlags=D3D11_CPU_ACCESS_READ;
    OK(d->CreateTexture2D(&td,nullptr,&stage));
    td.BindFlags=D3D11_BIND_DEPTH_STENCIL; td.Usage=D3D11_USAGE_DEFAULT; td.CPUAccessFlags=0; td.Format=DXGI_FORMAT_D32_FLOAT;
    OK(d->CreateTexture2D(&td,nullptr,&depth));
    ComPtr<ID3D11DepthStencilView> dsv;
    OK(d->CreateDepthStencilView(depth.Get(),nullptr,&dsv));
    c->OMSetRenderTargets(1,rtv.GetAddressOf(),dsv.Get());
    D3D11_VIEWPORT vp={0,0,8,8,0,1};
    c->RSSetViewports(1,&vp);
    D3D11_SAMPLER_DESC sd={};
    sd.AddressU=sd.AddressV=sd.AddressW=D3D11_TEXTURE_ADDRESS_WRAP;
    sd.ComparisonFunc=D3D11_COMPARISON_NEVER;
    ComPtr<ID3D11SamplerState> sampler;
    OK(d->CreateSamplerState(&sd,&sampler));
    c->PSSetSamplers(0,1,sampler.GetAddressOf());
    float identity[]={1,0,0,0,0,1,0,0,0,0,1,0,0,0,0,1};
    c5r::NormalMap valid;
    for(auto layout:{c5r::NormalUV::Landmark,c5r::NormalUV::Unit}) {
        c5r::NormalPass pass(layout);
        for(int trial=0;trial<4;++trial) {
            const float color[]={.5f,.5f,.5f,.25f};
            c->ClearRenderTargetView(rtv.Get(),color);
            c->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,trial==2?.25f:.5f,0);
            c5r::NormalMap map;
            map.file=std::to_string(trial);
            map.strength=1;
            UINT words[33]={0x20534444,124,0x100f,1,1,4};
            words[19]=32; words[20]=65; words[22]=32; words[23]=255; words[24]=65280;
            words[25]=0xff0000; words[26]=0xff000000; words[27]=4096;
            words[32]=trial==1?0xffff8080:0xffff80b0;
            map.bytes.resize(trial==3?4:sizeof(words));
            std::memcpy(map.bytes.data(),words,map.bytes.size());
            if(trial==0) valid=map;
            pass.draw(c.Get(),map,vp,identity,3,1,0,0,nullptr,nullptr,nullptr);
            c->CopyResource(stage.Get(),rt.Get());
            D3D11_MAPPED_SUBRESOURCE ms={};
            OK(c->Map(stage.Get(),0,D3D11_MAP_READ,0,&ms));
            auto pixel=static_cast<unsigned char*>(ms.pData)+4*ms.RowPitch+16;
            int value=pixel[0], alpha=pixel[3];
            c->Unmap(stage.Get(),0);
            std::printf("layout %d trial %d rgb %d alpha %d\n",int(layout),trial,value,alpha);
            CHECK(alpha==64);
            if(trial==0) CHECK(layout==c5r::NormalUV::Unit ? value>130 : value<125);
            else CHECK(value>=127 && value<=129);
        }
    }
    // Degenerate UVs must be neutral even on the two-factor blend path.
    const char flatSource[]=R"(
    void main(uint id:SV_VertexID,out float4 pos:SV_Position,out float4 a:TEXCOORD0) {
        float2 uv=float2(id==1?2:0,id==2?2:0);
        pos=float4(uv*float2(2,-2)+float2(-1,1),.5,1);
        a=float4(.5,.5,0,0);
    })";
    ComPtr<ID3DBlob> flatCode;
    ComPtr<ID3D11VertexShader> flatVS;
    OK(D3DCompile(flatSource,sizeof(flatSource)-1,nullptr,nullptr,nullptr,"main","vs_5_0",0,0,&flatCode,nullptr));
    OK(d->CreateVertexShader(flatCode->GetBufferPointer(),flatCode->GetBufferSize(),nullptr,&flatVS));
    c->VSSetShader(flatVS.Get(),nullptr,0);
    c5r::NormalPass flat(c5r::NormalUV::Landmark);
    const float grey[]={.5f,.5f,.5f,.25f};
    c->ClearRenderTargetView(rtv.Get(),grey);
    flat.draw(c.Get(),valid,vp,identity,3,1,0,0,nullptr,nullptr,nullptr);
    c->CopyResource(stage.Get(),rt.Get());
    D3D11_MAPPED_SUBRESOURCE flatRead={};
    OK(c->Map(stage.Get(),0,D3D11_MAP_READ,0,&flatRead));
    const int neutral=static_cast<unsigned char*>(flatRead.pData)[4*flatRead.RowPitch+16];
    c->Unmap(stage.Get(),0);
    std::printf("degenerate UV rgb %d\n",neutral);
    CHECK(neutral>=127 && neutral<=129);
    c->VSSetShader(vs.Get(),nullptr,0);
    // ServerUnits=0: stock unit vertex output, no access to the camera CB.
    native_detail::Pipeline native;
    CHECK(native.init(d.Get()));
    struct Packet { native_detail::Header header; UINT pixel; } packet={};
    packet.pixel=0xffff80b0;
    native_detail::Entry e={};
    e.diffuse=7; e.width=e.height=e.levels=1; e.strength=e.green=1;
    e.format=DXGI_FORMAT_R8G8B8A8_UNORM;
    e.pitch[0]=4;
    e.offset[0]=native_detail::MaxBytes-2;
    CHECK(!native.add(d.Get(),&packet.header,e));
    e.offset[0]=sizeof(packet.header);
    CHECK(native.add(d.Get(),&packet.header,e));
    const float baseColor[]={.5f,.5f,.5f,.25f};
    c->ClearRenderTargetView(rtv.Get(),baseColor);
    c->ClearDepthStencilView(dsv.Get(),D3D11_CLEAR_DEPTH,.5f,0);
    c->OMSetBlendState(nullptr,baseColor,0x55555555u);
    c->OMSetDepthStencilState(nullptr,7);
    c->PSSetShaderResources(15,1,native.materials[0].srv.GetAddressOf());
    native.apply(c.Get(),native.materials[0],[&](){ c->DrawIndexed(3,0,0); });
    UINT ref=0,mask=0;
    float factors[4]={};
    ComPtr<ID3D11BlendState> blend;
    ComPtr<ID3D11DepthStencilState> ds;
    ComPtr<ID3D11ShaderResourceView> saved;
    c->OMGetBlendState(&blend,factors,&mask);
    c->OMGetDepthStencilState(&ds,&ref);
    c->PSGetShaderResources(15,1,&saved);
    CHECK(saved.Get()==native.materials[0].srv.Get() && !blend && !ds && ref==7 && mask==0x55555555u);
    c->CopyResource(stage.Get(),rt.Get());
    D3D11_MAPPED_SUBRESOURCE read={};
    OK(c->Map(stage.Get(),0,D3D11_MAP_READ,0,&read));
    auto rgba=static_cast<unsigned char*>(read.pData)+4*read.RowPitch+16;
    const int red=rgba[0],alpha=rgba[3];
    c->Unmap(stage.Get(),0);
    std::printf("native unit rgb %d alpha %d\n",red,alpha);
    CHECK(red>130 && alpha==64);
    return 0;
}
