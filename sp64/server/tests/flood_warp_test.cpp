#include "flood/pass.h"
#include "srv_render_scene.h"
#include <cstdio>
#define CHECK(x)                                                               \
  do {                                                                         \
    if (!(x)) {                                                                \
      printf("Failed line %d\n", __LINE__);                                    \
      return 1;                                                                \
    }                                                                          \
  } while (0)
int main() {
  using namespace floodlab;
  ComPtr<ID3D11Device> dev;
  ComPtr<ID3D11DeviceContext> ctx;
  CHECK(SUCCEEDED(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0,
                                    nullptr, 0, D3D11_SDK_VERSION, &dev,
                                    nullptr, &ctx)));
  D3D11_TEXTURE2D_DESC td = {128,
                             128,
                             1,
                             1,
                             DXGI_FORMAT_R8G8B8A8_UNORM,
                             {1, 0},
                             D3D11_USAGE_DEFAULT,
                             D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> color, depth, copy;
  ComPtr<ID3D11RenderTargetView> rt;
  ComPtr<ID3D11DepthStencilView> ds;
  CHECK(SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &color)));
  CHECK(SUCCEEDED(dev->CreateRenderTargetView(color.Get(), nullptr, &rt)));
  td.BindFlags = 0;
  td.Usage = D3D11_USAGE_STAGING;
  td.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  CHECK(SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &copy)));
  td.BindFlags = D3D11_BIND_DEPTH_STENCIL;
  td.Usage = D3D11_USAGE_DEFAULT;
  td.CPUAccessFlags = 0;
  td.Format = DXGI_FORMAT_D32_FLOAT;
  CHECK(SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &depth)));
  CHECK(SUCCEEDED(dev->CreateDepthStencilView(depth.Get(), nullptr, &ds)));
  c5r::heightfield::HeightGrid g;
  g.mapW = g.mapH = 8;
  g.samplesX = g.samplesY = 512;
  g.ox = 256;
  g.oy = 256 * g.sy;
  g.hexToWorld[0] = 64;
  g.hexToWorld[4] = 32;
  g.hexToWorld[5] = 64;
  g.h.resize(512 * 512, 55 * 256);
  for (int i = 0; i < 512 * 512; i++)
    if (abs(i % 512 - 256) < 12)
      g.h[i] = 48 * 256;
  srvrender::greatriver::RiverPlan plan;
  plan.sections.resize(1);
  for (int i = -100; i <= 100; i++) {
    srvrender::greatriver::BankSection b = {};
    b.surfaceZ = 10;
    b.centre.y = float(i);
    plan.sections[0].push_back(b);
  }
  std::vector<c5r::fow::PlotState> states(64, c5r::fow::PlotState::Visible);
  c5r::terrain::Camera cam;
  cam.width = cam.height = 128;
  cam.view[0] = cam.view[5] = cam.view[10] = cam.view[15] = cam.proj[15] = 1;
  cam.proj[0] = cam.proj[5] = 1.f / 128;
  cam.proj[10] = .04f;
  std::shared_ptr<Pass> pass;
  SurfaceInputs art = {};
  cam.camWorld[14] = 250;
  cam.camWorld[15] = 1;
  unsigned clock = 100;
  int blue = 0, field = 0, pools = 0;
  bool covered[128][128] = {};
  int outside = 0;
  int mud = 70;
  int upper = 0, lower = 0;
  auto draw = [&](int value, unsigned gen) {
    SPFloodLabV1(4, 4, value, 2, mud);
    float zero[4] = {};
    ctx->ClearRenderTargetView(rt.Get(), zero);
    ctx->ClearDepthStencilView(ds.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    if (active)
      render(pass, dev.Get(), ctx.Get(), rt.Get(), ds.Get(), cam, g, &plan, 8,
             8, states, gen, art, clock);
    ctx->CopyResource(copy.Get(), color.Get());
    D3D11_MAPPED_SUBRESOURCE m = {};
    if (FAILED(ctx->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m)))
      return -1;
    int n = 0;
    upper = lower = pools = 0;
    field = static_cast<unsigned char *>(m.pData)[64 * m.RowPitch + 89 * 4];
    blue = static_cast<unsigned char *>(m.pData)[64 * m.RowPitch + 64 * 4 + 2];
    for (int y = 0; y < 128; y++)
      for (int x = 0; x < 128; x++) {
        bool visible = ((unsigned char *)m.pData)[m.RowPitch * y + x * 4] != 0;
        const auto* pixel=static_cast<unsigned char*>(m.pData)+m.RowPitch*y+x*4;
        if (visible && pixel[2]>30 && pixel[2]>pixel[0]) ++pools;
        n += visible;
        (y < 64 ? upper : lower) += visible;
        if (value)
          covered[y][x] = visible;
        else if (visible && !covered[y][x])
          ++outside;
      }
    ctx->Unmap(copy.Get(), 0);
    return n;
  };
  int low = draw(50, 1);
  int fringe = draw(0, 1);
  CHECK(fringe >= 0 && field == 0 && blue == 0); // legacy tint disabled
  int high = draw(200, 1);
  outside = 0;
  int wet = draw(0, 1);
  CHECK(outside == 0);
  printf("high %d wet %d blue %d active %d\n", high, wet, blue,
         int(active.load()));
  CHECK(wet == 0 && field == 0 && fringe == 0 && blue == 0 &&
        active); // permanent river stays clear
  CHECK(SPFloodLabV1(32032, 32032, 2, 0, 0) == 2400);
  CHECK(SPFloodLabV1(36036, 36036, 1, 0, 0) == 2402);
  int bankPixels = draw(0, 1);
  printf("wet material pixels=%d\n", bankPixels);
  CHECK(bankPixels > 0 && blue == 0);
  printf("flat puddle pixels=%d\n",pools);
  CHECK(pools>0 && pools<bankPixels/2);
  CHECK(draw(0, 2) == bankPixels); // fog refresh, same visible ground
  CHECK(SPFloodLabV1(32032, 32032, 1, 0, 0) == 2402);
  CHECK(draw(0, 1) == bankPixels);
  CHECK(SPFloodLabV1(32032, 32032, 0, 0, 0) == 2400);
  CHECK(SPFloodLabV1(36036, 36036, 2, 0, 0) == 2402);
  CHECK(draw(0, 1) == bankPixels);
  CHECK(SPFloodLabV1(36036, 36036, 0, 0, 0) == 2400);
  CHECK(draw(0, 1) == 0);
  clock += 20000;
  CHECK(draw(0, 1) == 0 && !active);
  CHECK(draw(200, 1) > 0 && draw(0, 1) == 0 && active);
  reset();
  int off = draw(0, 1);
  CHECK(!active);
  printf("exposed bank pixels=%d, dried and reset OK\n", wet);
  // Constant slope texture and a blue reflection to exercise the optional
  // water bindings independently of the game install.
  td.Width = td.Height = 1;
  td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
  td.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
  ComPtr<ID3D11ShaderResourceView> views[2];
  unsigned pixels[] = {0xff008080u, 0xffff0000u};
  for (unsigned i = 0; i < 2; ++i) {
    ComPtr<ID3D11Texture2D> texture;
    D3D11_SUBRESOURCE_DATA data = {&pixels[i], 4, 0};
    CHECK(SUCCEEDED(dev->CreateTexture2D(&td, &data, &texture)));
    CHECK(SUCCEEDED(
        dev->CreateShaderResourceView(texture.Get(), nullptr, &views[i])));
  }
  art = {views[0].Get(), views[0].Get(), nullptr, nullptr};
  CHECK(draw(200, 1) > 0);
  int base = blue;
  art.reflection = views[1].Get();
  art.reflectionVP = cam.proj;
  CHECK(draw(200, 1) > 0 && blue > base + 20);
  CHECK(SPFloodLabV1(32032, 32032, 2, 0, 0) == 2400);
  CHECK(SPFloodLabV1(32032, 32032, 1, 0, 0) == 2402 && active);
  int oldReflection = blue;
  art.reflection = nullptr;
  CHECK(draw(200, 1) > 0);
  int clearF2 = blue;
  art.reflection = views[1].Get();
  CHECK(draw(200, 1) > 0);
  printf("blue old %d/%d F2 %d/%d\n", base, oldReflection, clearF2, blue);
  CHECK(blue > clearF2 + 20);
  CHECK(SPFloodLabV1(32032, 32032, 2, 0, 0) == 2402);
  CHECK(SPFloodLabV1(32032, 32032, 0, 0, 0) == 2400 && active);
  CHECK(draw(200, 1) > 0);
  SPFloodLabV1(32032, 32032, 1, 0, 0);
  CHECK(SPFloodLabV1(35035, 35035, 2, 0, 0) == 35035);
  reset();
  mud = 1000 + (200 * 2201 + 550) * 101 + 70;
  CHECK(draw(110, 1) > 0);
  printf("wave early upper=%d lower=%d\n", upper, lower);
  CHECK(lower > upper);
  mud = 1000 + (200 * 2201 + 1650) * 101 + 70;
  CHECK(draw(157, 1) > 0);
  printf("wave late upper=%d lower=%d\n", upper, lower);
  CHECK(upper > lower);
  mud = 1000 + (200 * 2201 + 2200) * 101 + 70;
  CHECK(draw(0, 1) == 0);
  reset();
  mud = 70;
  // The two-tile slider limits the source reach. Floodwater can pass
  // 128 units from the cursor, but cannot touch the allocation boundary.
  CHECK(draw(250, 1) > 0);
  int beyond = 0;
  for (size_t i = 0; i < pass->surface.size(); ++i) {
    const auto &c = pass->surface[i];
    if (c.stage <= 0)
      continue;
    int x = int(i) % pass->gridSide, y = int(i) / pass->gridSide;
    CHECK(x > 1 && y > 1 && x < pass->gridSide - 2 && y < pass->gridSide - 2);
    float dx = c.x - pass->center[0], dy = c.y - pass->center[1];
    if (dx * dx + dy * dy > 128 * 128 && c.stage > c.threshold + .15f &&
        c.edge > 3)
      ++beyond;
  }
  printf("connected samples beyond former circle=%d\n", beyond);
  CHECK(beyond > 0);
  states[36] = c5r::fow::PlotState::Unexplored;
  int hidden = draw(200, 2);
  printf("pixels low=%d high=%d off=%d hidden=%d\n", low, high, off, hidden);
  CHECK(low > 0 && high > low && off == 0 && hidden == 0);
  // A shallow depression in the exposed floodplain should reflect the sky
  // before the residual film dries. Keep the channel itself untouched.
  reset();
  states[36]=c5r::fow::PlotState::Visible;
  art={};
  for(int y=240;y<=272;++y) for(int x=276;x<=308;++x) {
    int d=(x-292)*(x-292)+(y-256)*(y-256);
    if(d<144) g.h[y*512+x]=uint16_t(55*256-(144-d)*4);
  }
  SPFloodLabV1(36036,36036,1,0,0);
  CHECK(draw(200,3)>0);
  CHECK(draw(0,3)>0 && blue==0);
  printf("reflective puddles=%d pixels\n",pools);
  CHECK(pools>0);
  clock+=20000;
  CHECK(draw(0,3)==0 && !active);
}
