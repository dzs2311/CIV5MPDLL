#define NOMINMAX
#include "sunlit/basin.h"
#include <cstdio>
#include <d3d11.h>
#include <d3dcompiler.h>
using Microsoft::WRL::ComPtr;
const char *sources[] = {
#include "r79.hlsl.inc"
    ,
#include "current.hlsl.inc"
};
#define OK(x)                                                                  \
  if (FAILED(x)) {                                                             \
    printf("failed line %d\n", __LINE__);                                      \
    exit(2);                                                                   \
  }
int main(int argc, char **argv) {
  bool preview = argc == 2 && !strcmp(argv[1], "--preview");
  constexpr int frames = 36;
  std::vector<unsigned> cache;
  constexpr int area = 512 * 384;
  if (preview) {
    if (FindWindowW(L"R81Viewer", nullptr))
      return 0;
    SetPriorityClass(GetCurrentProcess(), BELOW_NORMAL_PRIORITY_CLASS);
    cache.resize(area * frames * 3);
  }
  ComPtr<ID3D11Device> dev;
  ComPtr<ID3D11DeviceContext> ctx;
  OK(D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, 0, nullptr, 0,
                       D3D11_SDK_VERSION, &dev, nullptr, &ctx))
  auto buffer = [&](void *p, UINT n, UINT flag = D3D11_BIND_CONSTANT_BUFFER) {
    D3D11_BUFFER_DESC desc = {n, D3D11_USAGE_DEFAULT, flag};
    D3D11_SUBRESOURCE_DATA data = {p};
    ComPtr<ID3D11Buffer> b;
    OK(dev->CreateBuffer(&desc, &data, &b)) return b;
  };
  auto read = [](const char *path) {
    FILE *f = fopen(path, "rb");
    if (!f)
      exit(3);
    fseek(f, 0, SEEK_END);
    std::vector<unsigned char> a(ftell(f));
    rewind(f);
    if (fread(a.data(), 1, a.size(), f) != a.size())
      exit(4);
    fclose(f);
    return a;
  };
  auto tex = [&](UINT slot, UINT w, UINT h, const char *file) {
    auto pixels = file ? read(file) : std::vector<unsigned char>(4, 255);
    if (pixels.size() != w * h * 4)
      exit(5);
    D3D11_TEXTURE2D_DESC d = {w,
                              h,
                              1,
                              1,
                              DXGI_FORMAT_R8G8B8A8_UNORM,
                              {1},
                              D3D11_USAGE_DEFAULT,
                              D3D11_BIND_SHADER_RESOURCE};
    D3D11_SUBRESOURCE_DATA s = {pixels.data(), 4 * w};
    ComPtr<ID3D11Texture2D> t;
    ComPtr<ID3D11ShaderResourceView> view;
    OK(dev->CreateTexture2D(&d, &s, &t))
    OK(dev->CreateShaderResourceView(t.Get(), nullptr, &view))
    ctx->PSSetShaderResources(slot, 1, view.GetAddressOf());
  };
  tex(0, 256, 256, "wave0");
  tex(2, 256, 256, "wave1");
  tex(5, 128, 32, "alpha");
  tex(10, 1, 1, nullptr);
  for (int i : {0, 5}) {
    D3D11_SAMPLER_DESC s = {};
    s.Filter = D3D11_FILTER_MIN_MAG_MIP_LINEAR;
    s.AddressU = s.AddressV = s.AddressW =
        i ? D3D11_TEXTURE_ADDRESS_CLAMP : D3D11_TEXTURE_ADDRESS_WRAP;
    s.MaxLOD = 10;
    s.ComparisonFunc = D3D11_COMPARISON_NEVER;
    ComPtr<ID3D11SamplerState> sampler;
    OK(dev->CreateSamplerState(&s, &sampler))
    ctx->PSSetSamplers(i, 1, sampler.GetAddressOf());
  }
  D3D11_TEXTURE2D_DESC d = {512,
                            384,
                            1,
                            1,
                            DXGI_FORMAT_R8G8B8A8_UNORM,
                            {1},
                            D3D11_USAGE_DEFAULT,
                            D3D11_BIND_RENDER_TARGET};
  ComPtr<ID3D11Texture2D> t, cpu;
  ComPtr<ID3D11RenderTargetView> rt;
  OK(dev->CreateTexture2D(&d, nullptr, &t))
  OK(dev->CreateRenderTargetView(t.Get(), nullptr, &rt))
  d.Usage = D3D11_USAGE_STAGING;
  d.BindFlags = 0;
  d.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
  OK(dev->CreateTexture2D(&d, nullptr, &cpu))
  ctx->OMSetRenderTargets(1, rt.GetAddressOf(), nullptr);
  D3D11_VIEWPORT port = {0, 0, 512, 384, 0, 1};
  ctx->RSSetViewports(1, &port);
  D3D11_RASTERIZER_DESC r = {D3D11_FILL_SOLID, D3D11_CULL_NONE};
  ComPtr<ID3D11RasterizerState> rs;
  OK(dev->CreateRasterizerState(&r, &rs)) ctx->RSSetState(rs.Get());
  ctx->IASetPrimitiveTopology(D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
  for (int j = preview ? 1 : 0; j < (preview ? 3 : 6); j++) {
    auto compile = [&](const char *entry, const char *profile) {
      ComPtr<ID3DBlob> blob, err;
      const char *src = j == 3 && !strcmp(entry, "ps")
                            ? "float4 ps():SV_Target{return float4(1,1,1,1);}"
                            : sources[j != 0];
      auto hr = D3DCompile(src, strlen(src), nullptr, nullptr, nullptr, entry,
                           profile, D3DCOMPILE_ENABLE_STRICTNESS, 0, &blob, &err);
      if (err)
        printf("%s", (char *)err->GetBufferPointer());
      OK(hr) return blob;
    };
    auto v = compile("vs", "vs_5_0"), p = compile("ps", "ps_5_0");
    ComPtr<ID3D11VertexShader> vs;
    ComPtr<ID3D11PixelShader> ps;
    OK(dev->CreateVertexShader(v->GetBufferPointer(), v->GetBufferSize(),
                               nullptr, &vs))
    OK(dev->CreatePixelShader(p->GetBufferPointer(), p->GetBufferSize(),
                              nullptr, &ps))
    ctx->VSSetShader(vs.Get(), nullptr, 0);
    ctx->PSSetShader(ps.Get(), nullptr, 0);
    D3D11_INPUT_ELEMENT_DESC el[] = {
        {"POSITION", 0, DXGI_FORMAT_R32G32B32_FLOAT},
        {"TEXCOORD", 0, DXGI_FORMAT_R32G32_FLOAT, 0, 12},
        {"TEXCOORD", 1, DXGI_FORMAT_R32G32_FLOAT, 0, 20}};
    ComPtr<ID3D11InputLayout> layout;
    OK(dev->CreateInputLayout(el, 3, v->GetBufferPointer(), v->GetBufferSize(),
                              &layout))
    ctx->IASetInputLayout(layout.Get());
    if (j == 5) {
      ID3D11ShaderResourceView *empty = nullptr;
      ctx->PSSetShaderResources(4,1,&empty);
      ctx->PSSetShaderResources(22,1,&empty);
    }
    if (j == 2)
      tex(4, 512, 384, "probe");
    for (int i = 0; i < 2; i++) {
      if (preview && j == 2 && i == 1)
        continue;
      if (j == 4 || preview) {
        tex(22, 512, 384, i ? "bank1" : "bank0");
        if (j == 4)
          tex(4, 512, 384, i ? "trees1" : "trees0");
      }
      sunlit::Basin basin;
      sunlit::Basin::Mesh m;
      m.stride = 32;
      m.indexFormat = 42;
      auto bytes = read(i ? "1.bin" : "0.bin");
      m.vb.assign(bytes.begin(), bytes.end());
      UINT count = bytes.size() / 32;
      m.ib.resize(count * 4);
      for (UINT k = 0; k < count; k++)
        memcpy(m.ib.data() + 4 * k, &k, 4);
      if (!basin.bake(dev.Get(), m))
        return 6;
      ctx->PSSetShaderResources(21, 1, basin.field.GetAddressOf());
      float x = i ? -1098 : -1148, y = i ? 505 : 500;
      float a[104] = {}, b[] = {2.7f, 0, 0, 0},
            dam[129*4] = {1,0,0,0,-1163, 490, -.6f, -.8f};
      b[3] = (j == 4 || preview) ? 1.f : 0.f;
      a[0] = 1.f / 52;
      a[5] = 1.f / 39;
      a[12] = -x / 52;
      a[13] = -y / 39;
      if(j==5){
        // Close inspection of the bar and the inside of the bend.
        a[0]=1.f/13; a[5]=1.f/9.75f;
        a[12]=-(i?-1104.f:-1139.f)/13;
        a[13]=-(i?501.f:485.f)/9.75f;
      }
      a[14] = .5;
      a[15] = 1;
      a[84] = x - 46;
      a[85] = y - 100;
      a[86] = 130;
      memcpy(a + 88, a, 16 * sizeof(float));
      auto frame = buffer(a, sizeof a), time = buffer(b, 16),
           site = buffer(dam, sizeof dam);
      ID3D11Buffer *cb[] = {frame.Get(), time.Get(), basin.constants.Get(),
                            nullptr, site.Get()};
      ctx->VSSetConstantBuffers(1, 5, cb);
      ctx->PSSetConstantBuffers(1, 5, cb);
      auto vb = buffer(bytes.data(), bytes.size(), D3D11_BIND_VERTEX_BUFFER);
      UINT stride = 32, off = 0;
      ctx->IASetVertexBuffers(0, 1, vb.GetAddressOf(), &stride, &off);
      float zero[4] = {};
      for (int k = 0; k < (preview ? frames : (j == 3 ? 1 : 7)); ++k) {
        {
          const float times[] = {2.7f,  3.115f, 3.125f, 3.135f,
                                 6.24f, 6.25f,  6.26f};
          b[0] = preview ? 2.7f + k * .1f : times[k];
          ctx->UpdateSubresource(time.Get(), 0, nullptr, b, 0, 0);
        }
        ctx->ClearRenderTargetView(rt.Get(), zero);
        ctx->Draw(count, 0);
        ctx->CopyResource(cpu.Get(), t.Get());
        D3D11_MAPPED_SUBRESOURCE map;
        OK(ctx->Map(cpu.Get(), 0, D3D11_MAP_READ, 0, &map))
        if (preview) {
          unsigned *dst = cache.data() + ((j == 2 ? 2 : i) * frames + k) * area;
          for (int row = 0; row < 384; ++row) {
            auto src = (unsigned char *)map.pData + row * map.RowPitch;
            for (int x = 0; x < 512; ++x, src += 4) {
              float alpha = src[3] / 255.f;
              auto channel = [&](int c, float base) {
                return unsigned(
                    255 *
                    powf(src[c] / 255.f * alpha + base * (1 - alpha), .4545f));
              };
              *dst++ = (channel(0, .22f) << 16) | (channel(1, .204f) << 8) |
                       channel(2, .124f);
            }
          }
          ctx->Unmap(cpu.Get(), 0);
          Sleep(12);
          continue;
        }
        char path[20];
        if (k)
          sprintf(path, "%d%d-%d.raw", i, j, k);
        else
          sprintf(path, "%d%d.raw", i, j);
        FILE *f = fopen(path, "wb");
        if (!f)
          return 7;
        for (int row = 0; row < 384; row++)
          fwrite((char *)map.pData + row * map.RowPitch, 4, 512, f);
        fclose(f);
        ctx->Unmap(cpu.Get(), 0);
      }
    }
  }

  if (!preview)
    return 0;
  WNDCLASSW wc = {};
  wc.lpfnWndProc = DefWindowProcW;
  wc.lpszClassName = L"R81Viewer";
  wc.hInstance = GetModuleHandleW(nullptr);
  wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
  if (!RegisterClassW(&wc))
    return 8;
  DWORD style = WS_CAPTION | WS_SYSMENU | WS_MINIMIZEBOX;
  RECT rect = {0, 0, 512, 384};
  AdjustWindowRect(&rect, style, FALSE);
  HWND win = CreateWindowW(
      wc.lpszClassName,
      L"R81g Preview | 1 Pool  2 Bend  3 Reflection  Space Pause  Esc Exit",
      style, CW_USEDEFAULT, CW_USEDEFAULT, rect.right - rect.left,
      rect.bottom - rect.top, nullptr, nullptr, wc.hInstance, nullptr);
  if (!win)
    return 9;
  BITMAPINFO info = {};
  info.bmiHeader = {sizeof(BITMAPINFOHEADER), 512, -384, 1, 32, BI_RGB};
  ShowWindow(win, SW_SHOW);
  ShowWindow(win, SW_RESTORE);
  UpdateWindow(win);
  int mode = 0, k = 0;
  bool paused = false;
  SetTimer(win, 1, 100, nullptr);
  MSG msg;
  while (IsWindow(win) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
    if (msg.message == WM_KEYDOWN) {
      if (msg.wParam == VK_ESCAPE)
        break;
      if (msg.wParam == VK_SPACE)
        paused = !paused;
      if (msg.wParam >= 49 && msg.wParam <= 51)
        mode = int(msg.wParam) - 49;
      InvalidateRect(win, nullptr, FALSE);
    } else if (msg.message == WM_TIMER && !paused && !IsIconic(win)) {
      k = (k + 1) % frames;
      InvalidateRect(win, nullptr, FALSE);
    } else if (msg.message == WM_PAINT && msg.hwnd == win) {
      PAINTSTRUCT paint;
      auto dc = BeginPaint(win, &paint);
      SetDIBitsToDevice(dc, 0, 0, 512, 384, 0, 0, 0, 384,
                        cache.data() + (mode * frames + k) * area, &info,
                        DIB_RGB_COLORS);
      EndPaint(win, &paint);
    } else
      DispatchMessageW(&msg);
  }
  if (IsWindow(win))
    DestroyWindow(win);
}
