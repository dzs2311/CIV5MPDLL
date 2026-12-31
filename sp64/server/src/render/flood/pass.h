#pragma once
#include "c5r/fow/fow.h"
#include "solver.h"
#include "srv_greatriver.h"
#include <atomic>
#include <d3dcompiler.h>
#include <memory>
#include <mutex>
#include <wrl/client.h>

namespace floodlab {
using Microsoft::WRL::ComPtr;
struct Request {
  int x = -1, y = -1, rise = 0, radius = 0, mud = 0;
};
static std::mutex gate;
static Request current;
static std::atomic<int> result{0};
static std::atomic<bool> active{false};
// One local mailbox, never replicated or serialized. This header belongs to
// srv_render_scene.cpp only.
extern "C" __declspec(dllexport) int SPFloodLabV1(int x, int y, int rise,
                                                  int radius, int mud) {
  std::lock_guard<std::mutex> lock(gate);
  if (x < 0 || y < 0 || rise <= 0) {
    current = Request();
    active = false;
    result = 0;
    return 0;
  }
  if (x > 255 || y > 255 || rise > 250 || radius < 1 || radius > 4 || mud < 0 ||
      mud > 100)
    return -2;
  if (current.x != x || current.y != y || current.radius != radius)
    result = 0;
  current = {x, y, rise, radius, mud};
  active = true;
  return result.load();
}
inline void reset() { SPFloodLabV1(-1, -1, 0, 0, 0); }
static const char shader[] = R"shader(
cbuffer C:register(b0){row_major float4x4 view;row_major float4x4 proj;float4 params;float4 river;float4 origin;float4 eye;row_major float4x4 reflVP;}
Texture2D gentle:register(t0);
Texture2D rough:register(t1);
Texture2D reflected:register(t2);
SamplerState wrapWave:register(s0);
struct V{float4 pos:SV_Position;float4 data:TEXCOORD0;float3 mask:TEXCOORD1;};
V vs(float4 p:POSITION,float3 mask:TEXCOORD0){
 V o;
 float z=lerp(params.x+params.y,river.z,smoothstep(0,6,mask.y));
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
float4 ps(V v):SV_Target{
 float2 p=v.data.xy;
 float2 q=float2(dot(p,river.xy),dot(p,float2(-river.y,river.x)));
 float time=params.w;
 float depth=params.y-v.data.z;
 float front=params.y-v.data.w;
 float2 stream=q-float2(2.45*time,0);
 float eddy=noise(p*.076);
 float silt=noise(stream*float2(.037,.095)+eddy*1.35);
 float offshore=v.mask.y;
 float sea=smoothstep(0,7,offshore);
 float rim=min(depth,front);
 float softness=clamp(fwidth(rim)*1.3,.055,.24);
 float wet=smoothstep(0,softness+.045,rim-.08*(eddy-.35));
 float fade=smoothstep(1.35,lerp(6.5,3.5,smoothstep(.35,1.05,depth)),v.mask.x+.42*(eddy-.5));
 fade*=1-smoothstep(2,23,offshore+3*(silt-.5));
 // Overlapping currents. Use the game's filtered slope maps, not brightness noise.
 float2 drift=float2(eddy-.5,silt-.5);
 float2 uv=(stream+drift*3.2)/float2(114,40);
 float2 crossed=float2(.8*q.x+.6*q.y,.8*q.y-.6*q.x);
 float2 uv2=(crossed-float2(1.58,-.45)*time+drift*1.8)/float2(76,28);
 float2 swell=gentle.Sample(wrapWave,uv).rg-.5;
 float2 ripple=rough.Sample(wrapWave,uv2).rg-.5;
 float2 localSlope=swell*2.1+float2(.8*ripple.x-.6*ripple.y,.6*ripple.x+.8*ripple.y)*(.44+.24*smoothstep(.3,1.8,params.y));
 float chop=noise(stream*.38+drift);
 if(origin.w<.5) localSlope=float2(chop-.5,noise(uv2*8)-.5)*.14;
 float2 slope=river.xy*localSlope.x+float2(-river.y,river.x)*localSlope.y;
 float3 N=normalize(float3(-slope,1));
 float3 V=normalize(eye.xyz-float3(p,params.x+params.y)+float3(0,0,.001));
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
 float stage=smoothstep(0,1.15,params.y);
 float mud=params.z*(.51+.49*stage)*(1-.52*sea);
 float thick=1-exp2(-max(depth,0)*(.94+4.6*mud));
 float3 clearWater=lerp(float3(.115,.30,.32),float3(.064,.179,.218),thick);
 float3 sediment=lerp(float3(.585,.384,.176),float3(.43,.231,.087),thick);
 float3 body=lerp(clearWater,sediment,mud);
 body+=float3(.058,.007,-.028)*sin(3.14159*mud);
 body*=.82+.36*silt+.56*(dot(N,light)-.76);
 float3 water=lerp(body,sky,saturate(fresnel+.075+.115*saturate(.85-R.z)))+glint*float3(1,.93,.77);
 water=lerp(water,scene.rgb,.115*valid*saturate(scene.a));
 // The lab radius is not a physical bank. Dissolve the outer ring rather
 // than drawing a bright foam arc where the preview stops.
 float radial=saturate((params.y+.76*10.4)/10.4);
 float remaining=radial-length(p-origin.xy)*origin.z;
 float boundary=smoothstep(0,.055+.095*sea,remaining+.022*(eddy-.6));
 fade*=boundary;
 float foam=(1-smoothstep(.035,.18,rim+.065*(chop-.5)))*(1-sea)*boundary;
 foam*=smoothstep(.22,.74,chop*.65+eddy*.35);
 float alpha=fade*wet*(.29+.695*thick)*(1-.43*sea);
 alpha*=lerp(.55,1,smoothstep(.0,.77,params.y));
 alpha*=lerp(v.mask.z,1,smoothstep(.43,.95,params.y));
 clip(alpha-.024);
 return float4(lerp(water,float3(.94,.91,.77),foam*.61),alpha);
}
)shader";
struct Frame {
  float view[16], proj[16], params[4], river[4], origin[4], eye[4], reflVP[16];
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
  Request key;
  uint64_t fog = 0;
  float center[2] = {};
  float level = 0, seaLevel = 0, flowX = 0, flowY = 1;
  UINT indices = 0;
  std::vector<float> reached;
  bool init(ID3D11Device *dev) {
    ComPtr<ID3DBlob> v, p, err;
    if (FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr,
                          "vs", "vs_5_0", 0, 0, &v, &err)) ||
        FAILED(D3DCompile(shader, sizeof(shader) - 1, nullptr, nullptr, nullptr,
                          "ps", "ps_5_0", 0, 0, &p, &err)))
      return false;
    D3D11_INPUT_ELEMENT_DESC input[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32A32_FLOAT, 0, 0,
         D3D11_INPUT_PER_VERTEX_DATA, 0},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32B32_FLOAT, 0,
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
    for (const auto &section : plan.sections)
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
        }
      }
    if (!path)
      return false;
    const int radius = r.radius * 64, side = radius + 1;
    std::vector<Sample> cells(size_t(side * side));
    std::vector<int> seeds;
    // Use actual plot centres for the staggered hex grid. Unseen cells are
    // barriers.
    std::vector<float> nearest(cells.size(), 1e8f);
    for (int y = (std::max)(0, r.y - 6); y <= (std::min)(h - 1, r.y + 6); ++y)
      for (int x = (std::max)(0, r.x - 6); x <= (std::min)(w - 1, r.x + 6);
           ++x) {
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
      float range = std::sqrt(float(dx * dx + dy * dy)) / radius;
      if (range > 1 || nearest[k] > 38 * 38 ||
          states[a.plot] != c5r::fow::PlotState::Visible)
        a.plot = -1;
      a.offshore = a.ground + level < grid.waterZ ? 1.f : 0.f;
      a.threshold = 1000;
    }
    for (const auto &b : *path) {
      int i = int(std::lround((b.centre.x - xy[0] + radius) * .5f)),
          j = int(std::lround((b.centre.y - xy[1] + radius) * .5f));
      if (i >= 0 && j >= 0 && i < side && j < side)
        seeds.push_back(j * side + i);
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
    std::vector<UINT> triangles;
    std::vector<float> first(states.size(), 1000);
    reached.clear();
    for (int k = 0; k < side * side; ++k) {
      auto &a = cells[k];
      if (a.plot < 0 || a.threshold > 2.5f)
        continue;
      float dx = a.x - xy[0], dy = a.y - xy[1];
      a.threshold = (std::max)(
          a.threshold, (std::sqrt(dx * dx + dy * dy) / radius - .76f) * 10.4f);
      if (!a.offshore && a.edge > 2)
        first[a.plot] = (std::min)(first[a.plot], a.threshold);
      if (k % side == 0 || k < side)
        continue;
      if (cells[k - 1].threshold > 2.5f || cells[k - side].threshold > 2.5f ||
          cells[k - side - 1].threshold > 2.5f)
        continue;
      for (int v : {k - side - 1, k - side, k, k, k - 1, k - side - 1})
        triangles.push_back(UINT(v));
    }
    for (float t : first)
      if (t <= 2.5f)
        reached.push_back(t);
    if (triangles.empty())
      return false;
    auto upload = [&](const void *ptr, UINT bytes, UINT flags,
                      ComPtr<ID3D11Buffer> &dest) {
      D3D11_BUFFER_DESC d = {};
      d.BindFlags = flags;
      d.ByteWidth = bytes;
      d.Usage = D3D11_USAGE_IMMUTABLE;
      D3D11_SUBRESOURCE_DATA data = {};
      data.pSysMem = ptr;
      return SUCCEEDED(
          dev->CreateBuffer(&d, &data, dest.ReleaseAndGetAddressOf()));
    };
    indices = UINT(triangles.size());
    return upload(cells.data(), UINT(cells.size() * sizeof(Sample)),
                  D3D11_BIND_VERTEX_BUFFER, vb) &&
           upload(triangles.data(), indices * 4, D3D11_BIND_INDEX_BUFFER, ib);
  }
  void draw(ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rt,
            ID3D11DepthStencilView *ds, const c5r::terrain::Camera &cam,
            const Request &r, const SurfaceInputs &art) {
    Frame f = {};
    memcpy(f.view, cam.view, sizeof(f.view));
    memcpy(f.proj, cam.proj, sizeof(f.proj));
    f.origin[0] = center[0];
    f.origin[1] = center[1];
    f.origin[2] = 1.f / (r.radius * 64);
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
    rec->UpdateSubresource(constants.Get(), 0, nullptr, &f, 0, 0);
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
    rec->DrawIndexed(indices, 0, 0);
    ComPtr<ID3D11CommandList> cmd;
    if (FAILED(rec->FinishCommandList(FALSE, &cmd))) {
      result = -3;
      return;
    }
    ctx->ExecuteCommandList(cmd.Get(), TRUE);
    result = int(std::count_if(reached.begin(), reached.end(),
                               [&](float v) { return v <= f.params[1]; }));
  }
};
inline void render(std::shared_ptr<Pass> &pass, ID3D11Device *dev,
                   ID3D11DeviceContext *ctx, ID3D11RenderTargetView *rt,
                   ID3D11DepthStencilView *ds, const c5r::terrain::Camera &cam,
                   const c5r::heightfield::HeightGrid &grid,
                   const srvrender::greatriver::RiverPlan *plan, int w, int h,
                   const std::vector<c5r::fow::PlotState> &states,
                   uint64_t generation, const SurfaceInputs &art = {}) {
  Request r;
  {
    std::lock_guard<std::mutex> lock(gate);
    r = current;
  }
  if (!r.rise)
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
      pass->key.radius != r.radius || pass->fog != generation) {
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
  pass->draw(ctx, rt, ds, cam, r, art);
}
} // namespace floodlab
