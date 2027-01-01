#pragma once
#include "../sunlit/state.h"
#include "c5r/fow/fow.h"
#include "solver.h"
#include "srv_greatriver.h"
#include "wave.h"
#include <atomic>
#include <d3dcompiler.h>
#include <memory>
#include <mutex>
#include <wrl/client.h>

namespace floodlab {
using Microsoft::WRL::ComPtr;
struct Request {
  int x = -1, y = -1, rise = 0, radius = 0, mud = 0, tick = -1, peak = 0;
};
static std::mutex gate;
static Request current;
static unsigned resetId = 0;
static std::atomic<int> result{0};
static std::atomic<bool> wetEnabled{false};
static std::atomic<bool> f2{false};
static std::atomic<bool> active{false};
// One local mailbox, never replicated or serialized. This header belongs to
// srv_render_scene.cpp only.
extern "C" __declspec(dllexport) int SPFloodLabV1(int x, int y, int rise,
                                                  int radius, int mud) {
  if (x == 36036 && y == 36036 && !radius && !mud) {
    if (rise == 0 || rise == 1)
      wetEnabled.store(rise == 1);
    return wetEnabled.load() ? sunlit::On : sunlit::Stock;
  }
  if (x == 35035 && y == 35035 && !radius && !mud)
    return 35035;
  if (x == 32032 && y == 32032 && radius == 0 && mud == 0) {
    if (rise == 0 || rise == 1)
      f2.store(rise == 1);
    return f2.load() ? sunlit::On : sunlit::Stock;
  }
  if (x == 33033 && y == 33033 && radius == 0 && mud == 0)
    return sunlit::freshCommand(rise);
  if (x == 31031 && y == 31031 && radius == 0 && mud == 0)
    return sunlit::riverCommand(rise);
  if (x == 24024 && y == 24024 && radius == 0 && mud == 0)
    return sunlit::command(rise);
  std::lock_guard<std::mutex> lock(gate);
  if (x < 0 || y < 0 || rise < 0) {
    ++resetId;
    current = Request();
    active = false;
    result = 0;
    return 0;
  }
  // Keep the original five-argument bridge. Only a negotiated wave
  // request packs peak, centiseconds and turbidity into the final word.
  int tick = -1, peak = 0;
  if (mud >= 1000) {
    int packet = mud - 1000;
    mud = packet % 101;
    tick = packet / 101 % 2201;
    peak = packet / 101 / 2201;
    if (peak < 1 || peak > 250)
      return -2;
  }
  if (x > 255 || y > 255 || rise > 250 || radius < 1 || radius > 4 || mud < 0 ||
      mud > 100)
    return -2;
  if (current.x != x || current.y != y || current.radius != radius ||
      (current.tick < 0) != (tick < 0) || (tick >= 0 && tick < current.tick)) {
    ++resetId;
    result = 0;
    if (!rise) {
      current = Request();
      active = false;
      return 0;
    }
  }
  if (!rise && !active)
    return 0;
  current = {x, y, rise, radius, mud, tick, peak};
  active = true;
  return result.load();
}
inline void reset() { SPFloodLabV1(-1, -1, 0, 0, 0); }
static const char shader[] = R"shader(
cbuffer C:register(b0){row_major float4x4 view;row_major float4x4 proj;float4 params;float4 river;float4 origin;float4 eye;row_major float4x4 reflVP;float4 style;}
Texture2D gentle:register(t0);
Texture2D rough:register(t1);
Texture2D reflected:register(t2);
SamplerState wrapWave:register(s0);
struct V{float4 pos:SV_Position;float4 data:TEXCOORD0;float4 mask:TEXCOORD1;};
V vs(float4 p:POSITION,float4 mask:TEXCOORD0){
 V o;

 float z=lerp(params.x+mask.w,river.z,smoothstep(0,6,mask.y));
 o.pos=mul(mul(float4(p.xy,z+.045,1),view),proj);
 o.data=p;o.mask=mask;
 return o;
}
float hash2(float2 p){
 float3 a=frac(p.xyx*float3(.1031,.103,.0973));
 a+=dot(a,a.yzx+33.33);
 return frac((a.x+a.y)*a.z);
}
float noise(float2 p){
 float2 u=frac(p);u=u*u*(3-2*u);
 float2 i=floor(p);
 return lerp(lerp(hash2(i),hash2(i+float2(1,0)),u.x),
             lerp(hash2(i+float2(0,1)),hash2(i+1),u.x),u.y);
}
V groundVS(float4 p:POSITION,float4 mask:TEXCOORD0){
 V o;
 o.pos=mul(mul(float4(p.xy,params.x+p.z+.115,1),view),proj);
 o.data=p;o.mask=mask;
 return o;
}
float4 groundPS(V v):SV_Target{
 float arrival=max(v.data.w,v.data.z);
 // Exclude the permanent channel, plumes and the submerged floor.
 clip(min(v.data.z-.025,.001-v.mask.y));
 // Bank copy stores normalized time remaining and the local crest.
 float2 p=v.data.xy;
 // Preserve the original ground. Wet soil absorbs light, only hollows reflect.
 float2 warp=float2(noise(p*.091),noise(p*.081+21))-.5;
 float macro=noise(p*.055+warp*.47);
 float grain=noise(p*.51+warp*.66);
 float mottling=noise(p*.183+warp*.82);
 float life=saturate(v.mask.z);
 float edge=smoothstep(.015,.32,v.data.z)*smoothstep(.75,8.6,v.mask.x+1.65*(macro-.5));
 float margin=v.mask.w-arrival;
 edge*=smoothstep(.008,.29,margin+.082*(mottling-.5));
 float hollow=saturate(-v.mask.y);
 float retention=.61+.13*macro+.11*mottling+.15*hollow;
 float damp=smoothstep(1-retention,1,life);
 float sediment=params.z*(.24+.54*mottling+.22*grain)*smoothstep(.05,.68,margin);
 // F6.1: use the real ground as the destination of a low-opacity film.
 float basinDepth=hollow+.095*(grain-.5)+.14*(mottling-.5);
 float shoreline=.16+.60*(1-damp);
 float pool=smoothstep(shoreline-.14,shoreline+.24,basinDepth)*smoothstep(.19,.81,damp);
 float lip=1-smoothstep(0,.16,abs(basinDepth-shoreline));
 float settling=sediment*smoothstep(.37,.73,.5*mottling+.5*macro);
 float soil=damp*(.104+.088*macro+.052*mottling+.042*lip);
 float residue=settling*.078*smoothstep(.04,.48,life);
 float alpha=edge*min(.43,soil+residue+.21*pool);
 clip(alpha-.003);
 float3 tint=lerp(float3(.029,.042,.025),float3(.178,.119,.052),settling);
 float2 ripple=gentle.Sample(wrapWave,p/48).rg-.5;
 float4 projected=mul(float4(p,river.z,1),reflVP);
 float2 uv=projected.xy/max(projected.w,.001)*float2(.5,-.5)+.5+ripple*.005;
 float4 reflection=reflected.SampleLevel(wrapWave,saturate(uv),0);
 float valid=eye.w*step(.001,projected.w)*step(max(abs(uv.x-.5),abs(uv.y-.5)),.498);
 float3 sky=lerp(float3(.34,.36,.33),reflection.rgb,.52*valid*saturate(reflection.a));
 tint=lerp(tint,sky*float3(.63,.78,.83),pool*.71);
 return float4(tint,alpha);
}
float strandF(float2 pos,float2 axis){
 return .50*noise(pos)+.25*(noise(pos+axis)+noise(pos-axis));
}
float4 ps(V v):SV_Target{
 float2 p=v.data.xy;
 float2 q=float2(dot(p,river.xy),dot(p,float2(-river.y,river.x)));
 float time=params.w;
 float depth=v.mask.w-v.data.z;
 float front=v.mask.w-v.data.w;
 float2 stream=q-float2(2.45*time,0);
 float eddy=noise(p*.076);
 float silt=noise(stream*float2(.037,.095)+eddy*1.35);
 float offshore=v.mask.y;
 float sea=smoothstep(0,7,offshore);
 float rim=min(depth,front);
 float softness=clamp(fwidth(rim)*1.3,.055,.24);
 float wet=smoothstep(0,softness+.085,rim-.065*(eddy-.35));
 float fade=smoothstep(1.35,lerp(6.5,3.5,smoothstep(.35,1.05,depth)),v.mask.x+.42*(eddy-.5));
 fade*=1-smoothstep(2,23,offshore+3*(silt-.5));
 // Overlapping currents. Use the game's filtered slope maps, not brightness noise.
 float2 drift=float2(eddy-.5,silt-.5);
 float2 uv=(stream+drift*3.2)/float2(114,40);
 float2 crossed=float2(.8*q.x+.6*q.y,.8*q.y-.6*q.x);
 float2 uv2=(crossed-float2(1.58,-.45)*time+drift*1.8)/float2(76,28);
 float2 swell=gentle.Sample(wrapWave,uv).rg-.5;
 float2 ripple=rough.Sample(wrapWave,uv2).rg-.5;
 float2 localSlope=swell*2.1+float2(.8*ripple.x-.6*ripple.y,.6*ripple.x+.8*ripple.y)*(.44+.24*smoothstep(.3,1.8,v.mask.w));
 float chop=noise(stream*.38+drift);
 if(origin.w<.5) localSlope=float2(chop-.5,noise(uv2*8)-.5)*.14;
 float2 slope=river.xy*localSlope.x+float2(-river.y,river.x)*localSlope.y;
 float3 N=normalize(float3(-slope,1));
 float3 V=normalize(eye.xyz-float3(p,params.x+v.mask.w)+float3(0,0,.001));
 float3 R=reflect(-V,N);
 float facing=saturate(dot(N,V));
 float fresnel=.028+.36*pow(1-facing,4);
 float3 sky=lerp(float3(.85,.90,.91),float3(.27,.50,.68),saturate(R.z));
 float4 rp=mul(float4(p,river.z,1),reflVP);
 float2 st=rp.xy/max(.001,rp.w)*float2(.5,-.5)+.5+slope*.019;
 float4 scene=reflected.Sample(wrapWave,saturate(st));
 float valid=eye.w*step(.001,rp.w)*step(max(abs(st.x-.5),abs(st.y-.5)),.499);
 sky=lerp(sky,scene.rgb,valid*saturate(scene.a));
 float3 light=normalize(float3(-.34,.56,.76));
 float sun=saturate(dot(R,light));
 float glint=.055*pow(sun,10)+.092*pow(sun,62);
 // Stain builds as the water rises. Keep the deep channel readable at low stages.
 float stage=smoothstep(0,1.15,v.mask.w);
 float mud=params.z*(.51+.49*stage)*(1-.52*sea);
 float thick=1-exp2(-max(depth,0)*(.94+4.6*mud));
 float3 clearWater=lerp(float3(.115,.30,.32),float3(.064,.179,.218),thick);
 float3 sediment=lerp(float3(.585,.384,.176),float3(.43,.231,.087),thick);
 float3 body=lerp(clearWater,sediment,mud);
 body+=float3(.058,.007,-.028)*sin(3.14159*mud);
 body*=.82+.36*silt+.56*(dot(N,light)-.76);
 float3 water=lerp(body,sky,saturate(fresnel+.075+.115*saturate(.85-R.z)))+glint*float3(1,.93,.77);
 water=lerp(water,scene.rgb,.115*valid*saturate(scene.a));
 // Fade by local water depth and connected reach, never cursor distance.
 float boundary=smoothstep(0,.14,max(0,rim));
 float foam=(1-smoothstep(.035,.18,rim+.065*(chop-.5)))*(1-sea)*boundary;
 foam*=smoothstep(.22,.74,chop*.65+eddy*.35);
 float alpha=fade*wet*(.29+.695*thick)*(1-.43*sea);
 alpha*=lerp(.55,1,smoothstep(.0,.77,v.mask.w));
 alpha*=lerp(v.mask.z,1,smoothstep(.43,.95,v.mask.w));
 if(style.x>.5){
   // F6.1: stream coordinates already follow the live reach direction.
   float core=1-smoothstep(-.25,.65,v.data.z);
   float driftBand=noise(stream*float2(.093,.26)+drift);
   float banklet=strandF(stream*.18+drift,float2(1,0)*.8);
   float vein=strandF(stream*.51+drift,float2(1,0)*.9);
   float band=smoothstep(.45,.77,.50*banklet+.33*vein+.17*silt);
   float loadF=saturate(mud*(.69+.39*silt+.22*(banklet-.5)+.09*core));
   float deepF=smoothstep(.05,1.55,depth+.24*(eddy-.5));
   float3 clearF=lerp(float3(.155,.304,.244),float3(.039,.156,.166),deepF);
   float3 ochre=lerp(float3(.51,.351,.166),float3(.285,.161,.063),deepF);
   float3 suspension=lerp(clearF,ochre,loadF);
   suspension*=.89+.17*silt+.10*driftBand+.45*(dot(N,light)-.76);
   float tilt=dot(ripple,float2(-.67,.74))+.34*(chop-.5);
   float turbulence=.29+.54*core+.13*driftBand;
   tilt*=turbulence;
   suspension*=1-.15*core+.14*(eddy-.5)+.21*(banklet-.5);
   suspension=lerp(suspension,float3(.55,.363,.148),.34*loadF*band);
   float2 dpdx=ddx(p),dpdy=ddy(p);
   float det=dpdx.x*dpdy.y-dpdx.y*dpdy.x;
   float2 dh=float2(ddx(v.data.z),ddy(v.data.z));
   float2 bankSlope=float2(dh.x*dpdy.y-dh.y*dpdx.y,dh.y*dpdx.x-dh.x*dpdy.x)*sign(det)/max(.00001,abs(det));
   float collision=saturate(dot(bankSlope,river.xy)*3.6);
   float fast=smoothstep(.14,.75,core);
   float crest=1-smoothstep(.06,.37,abs(front-.28+.14*(banklet-.5)));
   float reflection=saturate(.053+fresnel*.78+.092*smoothstep(.0,.45,tilt));
   water=lerp(suspension,sky,reflection)+float3(1,.92,.76)*turbulence*(.39*glint+.13*pow(sun,165));
   water+=float3(.16,.165,.15)*tilt*(.42+.58*core);
   float broken=smoothstep(.46,.76,.6*chop+.4*driftBand);
   foam=.48*broken*(1-smoothstep(.025,.22,rim))+.14*core*broken*smoothstep(.6,.85,silt);
   float flecks=smoothstep(.54,.80,vein*.63+chop*.37);
   foam+=flecks*(.32*fast*band+.49*collision+.32*crest)*stage;
   water+=float3(.083,.094,.091)*(vein-.5)*(.45+.55*fast);
   alpha*=lerp(.60,1.,smoothstep(.015,.68,rim));
   foam*=boundary*(1-sea);
   water=lerp(water,scene.rgb,.08*valid*saturate(scene.a));
 }
 alpha*=smoothstep(.015,.21,v.mask.w);
 clip(alpha-.006);
 return float4(lerp(water,float3(.94,.91,.77),foam*.61),alpha);
}
)shader";
struct Frame {
  float view[16], proj[16], params[4], river[4], origin[4], eye[4], reflVP[16];
  float style[4];
};
struct SurfaceInputs {
  ID3D11ShaderResourceView *smooth, *rough, *reflection;
  const float *reflectionVP;
};
struct Pass {
  ComPtr<ID3D11DeviceContext> rec;
  ComPtr<ID3D11VertexShader> vs;
  ComPtr<ID3D11PixelShader> ps;
  ComPtr<ID3D11InputLayout> layout;
  ComPtr<ID3D11Buffer> constants, vb, ib;
  ComPtr<ID3D11RasterizerState> raster;
  ComPtr<ID3D11BlendState> blend;
  ComPtr<ID3D11SamplerState> sampler;
  ComPtr<ID3D11DepthStencilState> depth;
  ComPtr<ID3D11VertexShader> groundVS;
  ComPtr<ID3D11PixelShader> groundPS;
  ComPtr<ID3D11DepthStencilState> groundDepth;
  std::vector<Sample> surface, bank, mesh;
  std::vector<float> shore;
  std::vector<UINT> vertices;
  std::vector<unsigned> submerged;
  ComPtr<ID3D11Buffer> bankVB;
  std::vector<std::pair<int, int>> channel;
  int gridSide = 0, baseLoss = 2;
  int lastTick = -1, lastPeak = 0, coverage = 0;
  std::vector<unsigned char> counted;
  unsigned serial = 0;
  Request key;
  uint64_t fog = 0;
  float center[2] = {};
  float level = 0, seaLevel = 0, flowX = 0, flowY = 1;
  UINT indices = 0;

  bool init(ID3D11Device *dev) {
    ComPtr<ID3DBlob> v, p, err;
    if (FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr,
                          "vs", "vs_5_0", 0, 0, &v, &err)) ||
        FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr,
                          "ps", "ps_5_0", 0, 0, &p, &err)))
      return false;
    ComPtr<ID3DBlob> gv, gp;
    if (FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr,
                          "groundVS", "vs_5_0", 0, 0, &gv, &err)) ||
        FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr,
                          "groundPS", "ps_5_0", 0, 0, &gp, &err)) ||
        FAILED(dev->CreateVertexShader(
            gv->GetBufferPointer(), gv->GetBufferSize(), nullptr, &groundVS)) ||
        FAILED(dev->CreatePixelShader(gp->GetBufferPointer(),
                                      gp->GetBufferSize(), nullptr, &groundPS)))
      return false;
    D3D11_INPUT_ELEMENT_DESC input[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0,
         UINT(offsetof(Sample, edge)), D3D11_INPUT_PER_VERTEX_DATA, 0}};
    D3D11_BUFFER_DESC cb = {};
    cb.ByteWidth = sizeof(Frame);
    cb.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
    D3D11_RASTERIZER_DESC rs = {};
    rs.FillMode = D3D11_FILL_SOLID;
    rs.CullMode = D3D11_CULL_NONE;
    rs.DepthClipEnable = TRUE;
    D3D11_DEPTH_STENCIL_DESC ds = {};
    ds.DepthEnable = TRUE;
    ds.DepthFunc = D3D11_COMPARISON_LESS_EQUAL;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
    if (FAILED(dev->CreateDepthStencilState(&ds, &groundDepth)))
      return false;
    ds.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ALL;
    D3D11_BLEND_DESC bs = {};
    auto &b = bs.RenderTarget[0];
    b.BlendEnable = TRUE;
    b.SrcBlend = D3D11_BLEND_SRC_ALPHA;
    b.DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
    b.BlendOp = D3D11_BLEND_OP_ADD;
    b.SrcBlendAlpha = D3D11_BLEND_ZERO;
    b.DestBlendAlpha = D3D11_BLEND_ONE;
    b.BlendOpAlpha = D3D11_BLEND_OP_ADD;
    b.RenderTargetWriteMask = 15;
    D3D11_SAMPLER_DESC ss = {};
    ss.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    ss.AddressU = ss.AddressV = ss.AddressW = D3D11_TEXTURE_ADDRESS_WRAP;
    ss.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ss.MaxAnisotropy = 1;
    ss.MaxLOD = D3D11_FLOAT32_MAX;
    return SUCCEEDED(dev->CreateSamplerState(&ss, &sampler)) &&
           SUCCEEDED(dev->CreateDeferredContext(0, &rec)) &&
           SUCCEEDED(dev->CreateVertexShader(
               v->GetBufferPointer(), v->GetBufferSize(), nullptr, &vs)) &&
           SUCCEEDED(dev->CreatePixelShader(
               p->GetBufferPointer(), p->GetBufferSize(), nullptr, &ps)) &&
           SUCCEEDED(dev->CreateInputLayout(input, 2, v->GetBufferPointer(),
                                            v->GetBufferSize(), &layout)) &&
           SUCCEEDED(dev->CreateBuffer(&cb, nullptr, &constants)) &&
           SUCCEEDED(dev->CreateRasterizerState(&rs, &raster)) &&
           SUCCEEDED(dev->CreateBlendState(&bs, &blend)) &&
           SUCCEEDED(dev->CreateDepthStencilState(&ds, &depth));
  }
  bool build(ID3D11Device *dev, const Request &r,
             const c5r::heightfield::HeightGrid &grid,
             const srvrender::greatriver::RiverPlan &plan, int w, int h,
             const std::vector<c5r::fow::PlotState> &states) {
    using namespace srvrender::greatriver;
    if (r.x >= w || r.y >= h || states.size() != size_t(w * h) ||
        grid.h.empty() ||
        states[size_t(r.y * w + r.x)] != c5r::fow::PlotState::Visible)
      return false;
    float xy[2];
    c5r::arc::plotToWorldXY(grid, r.x, r.y, xy);
    center[0] = xy[0];
    center[1] = xy[1];
    const std::vector<BankSection> *path = nullptr;
    float best = 48 * 48;
    size_t anchor = 0;
    for (const auto &section : plan.sections) {
      size_t id = size_t(&section - plan.sections.data());
      if (r.tick >= 0 && id < plan.paths.size() && !plan.paths[id].bankDecal)
        continue;
      for (const auto &b : section) {
        float dx = b.centre.x - xy[0], dy = b.centre.y - xy[1],
              dist = dx * dx + dy * dy;
        if (dist < best) {
          best = dist;
          level = b.surfaceZ;
          seaLevel = grid.waterZ;
          float len =
              std::sqrt(b.normal.x * b.normal.x + b.normal.y * b.normal.y);
          flowX = len > .001f ? b.normal.y / len : 0.f;
          flowY = len > .001f ? -b.normal.x / len : 1.f;
          path = &section;
          anchor = size_t(&b - section.data());
        }
      }
    }
    if (!path)
      return false;
    // The slider limits source arc length. Reserve a dry halo beyond the
    // maximum travel of a 250 cm crest, even on a perfectly flat plain.
    WaveRoute route;
    route.trace(*path, anchor, float(r.radius * 64));
    float extent = 0;
    for (const auto &pt : route.line)
      if (std::abs(pt.s) <= route.span)
        extent = (std::max)(
            extent, (std::max)(std::abs(pt.x - xy[0]), std::abs(pt.y - xy[1])));
    baseLoss = (6 + r.radius - 1) / r.radius;
    const int radius = 2 * (int(std::ceil(extent * .5f)) + 250 / baseLoss + 10);
    const int side = radius + 1;
    gridSide = side;
    const int plots = radius / 48 + 3;
    std::vector<Sample> cells(size_t(side * side));
    std::vector<int> seeds;
    // Use actual plot centres for the staggered hex grid. Unseen cells are
    // barriers.
    std::vector<float> nearest(cells.size(), 1e8f);
    for (int y = (std::max)(0, r.y - plots);
         y <= (std::min)(h - 1, r.y + plots); ++y)
      for (int x = (std::max)(0, r.x - plots);
           x <= (std::min)(w - 1, r.x + plots); ++x) {
        float c[2];
        c5r::arc::plotToWorldXY(grid, x, y, c);
        const int cx = int(std::lround((c[0] - xy[0] + radius) * .5f)),
                  cy = int(std::lround((c[1] - xy[1] + radius) * .5f));
        for (int j = (std::max)(0, cy - 20); j <= (std::min)(side - 1, cy + 20);
             ++j)
          for (int i = (std::max)(0, cx - 20);
               i <= (std::min)(side - 1, cx + 20); ++i) {
            int k = j * side + i;
            float dx = xy[0] + 2 * i - radius - c[0],
                  dy = xy[1] + 2 * j - radius - c[1];
            if (dx * dx + dy * dy < nearest[k]) {
              nearest[k] = dx * dx + dy * dy;
              cells[k].plot = y * w + x;
            }
          }
      }
    for (int k = 0; k < side * side; ++k) {
      auto &a = cells[k];
      int dx = 2 * (k % side) - radius, dy = 2 * (k / side) - radius;
      a.x = xy[0] + dx;
      a.y = xy[1] + dy;
      a.ground = RiverTerrainZ(grid, {a.x, a.y}) - level;
      if (nearest[k] > 38 * 38 ||
          states[a.plot] != c5r::fow::PlotState::Visible)
        a.plot = -1;
      a.offshore = a.ground + level < grid.waterZ ? 1.f : 0.f;
      a.threshold = 1000;
    }
    channel.clear();
    lastTick = -1;
    for (const auto &b : *path) {
      const size_t index = size_t(&b - path->data());
      if (!route.contains(index) ||
          std::abs(route.line[index - route.first].s) > route.span)
        continue;
      int i = int(std::lround((b.centre.x - xy[0] + radius) * .5f)),
          j = int(std::lround((b.centre.y - xy[1] + radius) * .5f));
      if (i >= 0 && j >= 0 && i < side && j < side) {
        seeds.push_back(j * side + i);
        channel.emplace_back(seeds.back(),
                             int(route.band(b.centre.x, b.centre.y)));
      }
    }
    propagate(cells, side, seeds);
    finishSurface(cells, side);
    // A narrow tributary joins the stock river at its first section.
    // Taper only the appearance there, leaving reachability unchanged.
    for (size_t n = 0; n < plan.sections.size() && n < plan.paths.size(); ++n) {
      if (plan.paths[n].bankDecal || plan.sections[n].empty())
        continue;
      const auto &tip = plan.sections[n].front().centre;
      const auto &end = plan.sections[n].back().centre;
      float tx = end.x - tip.x, ty = end.y - tip.y;
      float len = std::sqrt(tx * tx + ty * ty);
      if (len < 1)
        continue;
      tx /= len;
      ty /= len;
      int u = int(std::lround((tip.x - xy[0] + radius) * .5f));
      int v = int(std::lround((tip.y - xy[1] + radius) * .5f));
      for (int y = (std::max)(0, v - 10); y <= (std::min)(side - 1, v + 10);
           ++y)
        for (int x = (std::max)(0, u - 10); x <= (std::min)(side - 1, u + 10);
             ++x) {
          auto &a = cells[y * side + x];
          float dx = a.x - tip.x, dy = a.y - tip.y;
          float along = dx * tx + dy * ty;
          float across = std::abs(dx * ty - dy * tx);
          float mix = (std::max)(0.f, 1.f - across / 14.f) *
                      (std::max)(0.f, 1.f - std::abs(along + 3.f) / 15.f);
          a.join = (std::min)(a.join, 1.f - .66f * mix);
        }
    }
    // Keep one ring of dry neighbours for interpolation. A maximum crest
    // bounds all playback frames, so padded grid cells need no GPU storage.
    std::vector<std::pair<int, int>> maximum;
    for (int seed : seeds)
      maximum.emplace_back(seed, 250);
    spreadCrest(cells, side, maximum, baseLoss);
    vertices.clear();
    std::vector<int> remap(cells.size(), -1);
    std::vector<UINT> triangles;

    counted.resize(states.size());
    for (int k = 0; k < side * side; ++k) {
      auto &a = cells[k];
      if (a.plot < 0 || a.threshold > 2.5f)
        continue;
      if (k % side == 0 || k < side)
        continue;
      if (cells[k - 1].threshold > 2.5f || cells[k - side].threshold > 2.5f ||
          cells[k - side - 1].threshold > 2.5f)
        continue;
      if (!a.stage && !cells[k - 1].stage && !cells[k - side].stage &&
          !cells[k - side - 1].stage)
        continue;
      for (int v : {k - side - 1, k - side, k, k, k - 1, k - side - 1}) {
        if (remap[v] < 0) {
          remap[v] = int(vertices.size());
          vertices.push_back(UINT(v));
        }
        triangles.push_back(UINT(remap[v]));
      }
    }
    if (triangles.empty())
      return false;
    auto upload = [&](const void *ptr, UINT bytes, UINT flags,
                      ComPtr<ID3D11Buffer> &dest) {
      D3D11_BUFFER_DESC d = {};
      d.BindFlags = flags;
      d.ByteWidth = bytes;
      d.Usage = flags == D3D11_BIND_VERTEX_BUFFER ? D3D11_USAGE_DEFAULT
                                                  : D3D11_USAGE_IMMUTABLE;
      D3D11_SUBRESOURCE_DATA data = {};
      data.pSysMem = ptr;
      return SUCCEEDED(
          dev->CreateBuffer(&d, &data, dest.ReleaseAndGetAddressOf()));
    };
    indices = UINT(triangles.size());
    surface = std::move(cells);
    mesh.resize(vertices.size());
    for (size_t i = 0; i < vertices.size(); ++i) {
      mesh[i] = surface[vertices[i]];
      mesh[i].stage = 0;
    }
    bank = mesh;
    // Encode shallow concavity in the bank-only offshore channel. Four
    // opposing pairs cancel planar slopes. Water vertices retain their data.
    for (size_t i=0;i<bank.size();++i) {
      auto &b=bank[i];
      b.edge=0;
      int k=int(vertices[i]);
      if (b.offshore>0 || b.ground<=0 || k%side<4 || k%side>=side-4 ||
          k/side<4 || k/side>=side-4) continue;
      float bowl=0;
      for(int offset : {4,4*side,3*side+3,3*side-3}){
        const auto &a=surface[k-offset], &z=surface[k+offset];
        if(a.plot<0 || z.plot<0 || a.offshore>0 || z.offshore>0) continue;
        bowl+=(std::max)(0.f,(std::min)(a.ground,z.ground)-b.ground);
      }
      b.offshore=-(std::min)(1.f,bowl*2.f);
    }
    submerged.assign(bank.size(), 0);
    for (auto &c : bank)
      c.stage = c.join = 0;
    if (!upload(bank.data(), UINT(bank.size() * sizeof(Sample)),
                D3D11_BIND_VERTEX_BUFFER, bankVB))
      return false;
    return upload(mesh.data(), UINT(mesh.size() * sizeof(Sample)),
                  D3D11_BIND_VERTEX_BUFFER, vb) &&
           upload(triangles.data(), indices * 4, D3D11_BIND_INDEX_BUFFER, ib);
  }
  void draw(ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rt,
            ID3D11DepthStencilView *ds, const c5r::terrain::Camera &cam,
            const Request &r, const SurfaceInputs &art, unsigned epoch,
            unsigned now) {
    Frame f = {};
    f.style[0] = f2.load() ? 1.f : 0.f;
    if (serial != epoch) {
      for (auto &c : bank)
        c.stage = c.join = 0;
      lastTick = -1;
      serial = epoch;
    }
    memcpy(f.view, cam.view, sizeof(f.view));
    memcpy(f.proj, cam.proj, sizeof(f.proj));
    f.origin[0] = center[0];
    f.origin[1] = center[1];

    f.river[0] = flowX;
    f.river[1] = flowY;
    f.river[2] = seaLevel;
    f.origin[3] = art.smooth && art.rough ? 1.f : 0.f;
    for (int i = 0; i < 3; i++) {
      f.eye[i] = cam.camWorld[15] != 0 ? cam.camWorld[12 + i]
                                       : -(cam.view[i * 4] * cam.view[12] +
                                           cam.view[i * 4 + 1] * cam.view[13] +
                                           cam.view[i * 4 + 2] * cam.view[14]);
    }
    if (art.reflection && art.reflectionVP) {
      memcpy(f.reflVP, art.reflectionVP, sizeof(f.reflVP));
      f.eye[3] = 1.f;
    }
    f.params[0] = level;
    f.params[1] = r.rise * .01f;
    f.params[2] = r.mud * .01f;
    f.params[3] = float(GetTickCount() % 600000) * .001f;

    D3D11_VIEWPORT vp = {0, 0, float(cam.width), float(cam.height), 0, 1};
    rec->RSSetViewports(1, &vp);
    rec->RSSetState(raster.Get());
    rec->OMSetRenderTargets(1, &rt, ds);
    rec->OMSetDepthStencilState(depth.Get(), 0);
    rec->OMSetBlendState(blend.Get(), nullptr, 0xffffffff);
    rec->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    rec->IASetInputLayout(layout.Get());
    UINT stride = sizeof(Sample), off = 0;
    rec->IASetVertexBuffers(0, 1, vb.GetAddressOf(), &stride, &off);
    rec->IASetIndexBuffer(ib.Get(), DXGI_FORMAT_R32_UINT, 0);
    rec->VSSetShader(vs.Get(), nullptr, 0);
    rec->PSSetShader(ps.Get(), nullptr, 0);
    rec->VSSetConstantBuffers(0, 1, constants.GetAddressOf());
    rec->PSSetConstantBuffers(0, 1, constants.GetAddressOf());
    ID3D11ShaderResourceView *views[] = {art.smooth, art.rough, art.reflection};
    rec->PSSetShaderResources(0, 3, views);
    rec->PSSetSamplers(0, 1, sampler.GetAddressOf());
    const int stageKey = r.tick < 0 ? r.rise : r.peak;
    if (lastTick != r.tick || lastPeak != stageKey) {
      std::vector<std::pair<int, int>> sources;
      sources.reserve(channel.size());
      for (auto seed : channel)
        sources.emplace_back(
            seed.first, r.tick < 0
                            ? r.rise
                            : WaveRoute::height(r.tick, r.peak, seed.second));
      // A lateral front should not outrun the rising main stem at small radii.
      int radiusSteps = r.radius * 32;
      int loss =
          r.tick < 0
              ? baseLoss
              : (std::max)(baseLoss, (r.peak + radiusSteps - 1) / radiusSteps);
      spreadCrest(surface, gridSide, sources, loss);
      shoreDistance(surface, gridSide, shore);
      std::fill(counted.begin(), counted.end(), 0);
      coverage = 0;
      for (size_t i = 0; i < vertices.size(); ++i) {
        auto &c = mesh[i];
        c.stage = surface[vertices[i]].stage;
        // Preserve the thin permanent channel. Widen the transition over
        // exposed floodplain without changing reachability or the wet bank.
        const float bed = (std::min)(1.f, (std::max)(0.f, -c.ground * 3.f));
        const float d = shore[vertices[i]];
        c.edge = (std::min)(surface[vertices[i]].edge,
                            1.25f + d * (.62f + 2.15f * bed));
        if (c.plot >= 0 && c.stage > .025f && c.stage > c.threshold + .025f &&
            !c.offshore && surface[vertices[i]].edge > 2 && !counted[c.plot]) {
          counted[c.plot] = 1;
          ++coverage;
        }
      }
      rec->UpdateSubresource(vb.Get(), 0, nullptr, mesh.data(), 0, 0);
      lastTick = r.tick;
      lastPeak = stageKey;
    }
    const int total = coverage;
    rec->UpdateSubresource(constants.Get(), 0, nullptr, &f, 0, 0);
    if (r.rise > 0)
      rec->DrawIndexed(indices, 0, 0);
    // Record actual connected coverage, even when the material is toggled off.
    // Keep the water vertex buffer intact for paused frames and style changes.
    bool visibleBank = false;
    for (size_t i = 0; i < mesh.size(); ++i) {
      auto &b = bank[i];
      if (b.ground <= 0 || b.offshore > 0)
        continue;
      float head = mesh[i].stage;
      float threshold = (std::max)(b.threshold, b.ground);
      if (head > threshold + .005f) {
        submerged[i] = now;
        b.edge = (std::max)(b.stage>0 ? b.edge : 0.f, mesh[i].edge);
        b.stage = (std::max)(head, b.stage);
        b.join = 0;
      } else if (b.stage > 0) {
        unsigned age = now - submerged[i];
        if (age >= 19000u) {
          b.stage = b.join = 0;
          continue;
        }
        b.join = 1.f - float(age) / 19000.f;
        visibleBank = true;
      }
    }
    if (visibleBank && wetEnabled.load()) {
      rec->UpdateSubresource(bankVB.Get(), 0, nullptr, bank.data(), 0, 0);
      rec->IASetVertexBuffers(0, 1, bankVB.GetAddressOf(), &stride, &off);
      rec->OMSetDepthStencilState(groundDepth.Get(), 0);
      rec->VSSetShader(groundVS.Get(), nullptr, 0);
      rec->PSSetShader(groundPS.Get(), nullptr, 0);
      rec->DrawIndexed(indices, 0, 0);
    }
    ComPtr<ID3D11CommandList> cmd;
    if (FAILED(rec->FinishCommandList(FALSE, &cmd))) {
      result = -3;
      return;
    }
    ctx->ExecuteCommandList(cmd.Get(), TRUE);
    result = total;
    if (!visibleBank && !r.rise) {
      std::lock_guard<std::mutex> lock(gate);
      if (resetId == epoch && !current.rise)
        active = false;
    }
  }
};
inline void render(std::shared_ptr<Pass> &pass, ID3D11Device *dev,
                   ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rt,
                   ID3D11DepthStencilView *ds, const c5r::terrain::Camera &cam,
                   const c5r::heightfield::HeightGrid &grid,
                   const srvrender::greatriver::RiverPlan *plan, int w, int h,
                   const std::vector<c5r::fow::PlotState> &states,
                   uint64_t generation, const SurfaceInputs &art = {},
                   unsigned now = GetTickCount()) {
  Request r;
  unsigned epoch;
  {
    std::lock_guard<std::mutex> lock(gate);
    r = current;
    epoch = resetId;
  }
  if (r.x < 0 || !active)
    return;
  if (!plan || !rt || !ds || !dev ||
      ctx->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
    result = -3;
    return;
  }
  if (!pass) {
    pass = std::make_shared<Pass>();
    if (!pass->init(dev)) {
      pass->rec.Reset();
      result = -3;
      return;
    }
  }
  if (!pass->rec) {
    result = -3;
    return;
  }
  if (pass->key.x != r.x || pass->key.y != r.y ||
      pass->key.radius != r.radius || (pass->key.tick < 0) != (r.tick < 0) ||
      pass->fog != generation) {
    pass->indices = 0;
    pass->key = r;
    pass->fog = generation;
    if (!pass->build(dev, r, grid, *plan, w, h, states))
      pass->indices = 0;
  }
  if (!pass->indices) {
    result = -2;
    return;
  }
  pass->draw(ctx, rt, ds, cam, r, art, epoch, now);
}
} // namespace floodlab
