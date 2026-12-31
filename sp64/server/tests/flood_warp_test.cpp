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
  int blue = 0;
  auto draw = [&](int value, unsigned gen) {
    SPFloodLabV1(4, 4, value, 2, 70);
    float zero[4] = {};
    ctx->ClearRenderTargetView(rt.Get(), zero);
    ctx->ClearDepthStencilView(ds.Get(), D3D11_CLEAR_DEPTH, 1, 0);
    if (active)
      render(pass, dev.Get(), ctx.Get(), rt.Get(), ds.Get(), cam, g, &plan, 8,
             8, states, gen, art);
    ctx->CopyResource(copy.Get(), color.Get());
    D3D11_MAPPED_SUBRESOURCE m = {};
    if (FAILED(ctx->Map(copy.Get(), 0, D3D11_MAP_READ, 0, &m)))
      return -1;
    int n = 0;
    blue = static_cast<unsigned char *>(m.pData)[64 * m.RowPitch + 64 * 4 + 2];
    for (int y = 0; y < 128; y++)
      for (int x = 0; x < 128; x++)
        n += ((unsigned char *)m.pData)[m.RowPitch * y + x * 4] != 0;
    ctx->Unmap(copy.Get(), 0);
    return n;
  };
  int low = draw(50, 1), high = draw(200, 1), off = draw(0, 1);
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
    CHECK(SUCCEEDED(dev->CreateShaderResourceView(texture.Get(), nullptr, &views[i])));
  }
  art = {views[0].Get(), views[0].Get(), nullptr, nullptr};
  CHECK(draw(200, 1) > 0);
  int base = blue;
  art.reflection = views[1].Get();
  art.reflectionVP = cam.proj;
  CHECK(draw(200, 1) > 0 && blue > base + 20);
  states[36] = c5r::fow::PlotState::Unexplored;
  int hidden = draw(200, 2);
  printf("pixels low=%d high=%d off=%d hidden=%d\n", low, high, off, hidden);
  CHECK(low > 0 && high > low && off == 0 && hidden == 0);
}
