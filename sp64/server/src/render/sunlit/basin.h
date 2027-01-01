#pragma once
#include "c5r/water/water.h"
#include <algorithm>
#include <cmath>
#include <cstring>
#include <wrl/client.h>

namespace sunlit {
struct Basin {
  using Mesh = c5r::water::Mesh;
  struct Point {
    float x, y, z, u, v, s, t, c;
  };
  struct Pixel {
    unsigned char distance, x, y, mouth;
  };
  struct Params {
    float grid[4], axis[256][4], size[256][4];
  };
  Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> field, sea;
  Microsoft::WRL::ComPtr<ID3D11Buffer> constants;
  Microsoft::WRL::ComPtr<ID3D11Texture2D> copy;
  UINT width = 0, height = 0;
  DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
  bool mouths = false;
  bool bake(ID3D11Device *dev, const Mesh &m) {
    if (m.stride != 32 || m.indexFormat != DXGI_FORMAT_R32_UINT || m.vb.empty())
      return false;
    float ox = 1e20f, oy = ox, right = -ox, topY = -oy;
    for (size_t i = 0; i + 32 <= m.vb.size(); i += 32) {
      Point p;
      std::memcpy(&p, m.vb.data() + i, 32);
      if (!(std::abs(p.x) < 1e7f && std::abs(p.y) < 1e7f))
        return false;
      ox = (std::min)(ox, p.x);
      oy = (std::min)(oy, p.y);
      right = (std::max)(right, p.x);
      topY = (std::max)(topY, p.y);
    }
    ox -= 96;
    oy -= 96;
    float step =
        (std::max)(.5f, (std::max)(right + 96 - ox, topY + 96 - oy) / 4094);
    int w = int((right + 96 - ox) / step) + 2,
        h = int((topY + 96 - oy) / step) + 2;
    std::vector<Pixel> a(size_t(w) * h);
    // Rasterise the union including canals before measuring distance to land.
    for (size_t j = 0; j + 12 <= m.ib.size(); j += 12) {
      uint32_t tri[3];
      memcpy(tri, &m.ib[j], 12);
      Point p[3];
      for (int i = 0; i < 3; ++i) {
        if (tri[i] >= m.vb.size() / 32)
          return false;
        memcpy(p + i, &m.vb[32 * tri[i]], 32);
        p[i].x = (p[i].x - ox) / step - .5f;
        p[i].y = (p[i].y - oy) / step - .5f;
      }
      auto A = p[0], B = p[1], C = p[2];
      float bx = B.x - A.x, by = B.y - A.y, cx = C.x - A.x, cy = C.y - A.y,
            det = bx * cy - cx * by;
      if (std::abs(det) < .0001f)
        continue;
      float fx = ((B.v - A.v) * cx - (C.v - A.v) * bx) / det,
            fy = ((B.v - A.v) * cy - (C.v - A.v) * by) / det;
      if (fx * ((B.u - A.u) * cy - (C.u - A.u) * by) / det +
              fy * ((C.u - A.u) * bx - (B.u - A.u) * cx) / det >
          0) {
        fx = -fx;
        fy = -fy;
      }
      float norm = (std::max)(.00001f, sqrtf(fx * fx + fy * fy));
      fx /= norm;
      fy /= norm;
      int l = (std::max)(1, int((std::min)({A.x, B.x, C.x}))),
          r = (std::min)(w - 2, int((std::max)({A.x, B.x, C.x})));
      int bot = (std::max)(1, int((std::min)({A.y, B.y, C.y}))),
          top = (std::min)(h - 2, int((std::max)({A.y, B.y, C.y})));
      for (int y = bot; y <= top; y++)
        for (int x = l; x <= r; x++) {
          float u = ((x - A.x) * cy - (y - A.y) * cx) / det,
                v = ((y - A.y) * bx - (x - A.x) * by) / det;
          if ((std::min)({u, v, 1 - u - v}) < -.0002f)
            continue;

          auto &q = a[y * w + x];
          q.distance = 255;
          q.x = (unsigned char)(127.5f + 127.f * fx);
          q.y = (unsigned char)(127.5f + 127.f * fy);
        }
    }
    // Packed chamfer distance in eighths of a world unit.
    const int straight = int(step * 8 + .5f),
              diagonal = int(step * 11.3137f + .5f);
    for (int s : {1, -1})
      for (int y = 1; y < h - 1; y++)
        for (int x = 1; x < w - 1; x++) {
          int i = s == 1 ? y * w + x : w * h - 1 - (y * w + x);
          auto &q = a[i];
          if (q.distance)
            q.distance = (unsigned char)(std::min)(
                {int(q.distance), a[i - s].distance + straight,
                 a[i - s * w].distance + straight,
                 a[i - s * w - 1].distance + diagonal,
                 a[i - s * w + 1].distance + diagonal});
        }
    Params data = {};
    data.grid[0] = ox;
    data.grid[1] = oy;
    data.grid[2] = 1.f / (step * w);
    data.grid[3] = 1.f / (step * h);
    // Alpha selects the nearest outlet locally. Index zero is inland.
    int id = 0;
    for (const auto &b : m.mouths) {
      if (id == 255)
        break;
      ++id;
      auto axis = data.axis[id];
      axis[0] = b.x;
      axis[1] = b.y;
      axis[2] = b.dx;
      axis[3] = b.dy;
      data.size[id][0] = b.scale;
      data.size[id][1] = 18.f * b.scale;
      int cx = int((b.x - ox) / step), cy = int((b.y - oy) / step),
          r = int(92 / step) + 1;
      for (int y = (std::max)(0, cy - r); y <= (std::min)(h - 1, cy + r); y++)
        for (int x = (std::max)(0, cx - r); x <= (std::min)(w - 1, cx + r);
             x++) {
          auto &k = a[y * w + x].mouth;
          float px = ox + (x + .5f) * step, py = oy + (y + .5f) * step;
          auto dist = [&](int j) {
            float dx = px - data.axis[j][0], dy = py - data.axis[j][1];
            return dx * dx + dy * dy;
          };
          if (!k || dist(id) < dist(k))
            k = (unsigned char)id;
        }
    }
    mouths = id > 0;
    D3D11_TEXTURE2D_DESC td = {UINT(w),
                               UINT(h),
                               1,
                               1,
                               DXGI_FORMAT_R8G8B8A8_UNORM,
                               {1, 0},
                               D3D11_USAGE_IMMUTABLE,
                               D3D11_BIND_SHADER_RESOURCE};
    D3D11_SUBRESOURCE_DATA pixels = {a.data(), UINT(w * 4), 0},
                           cb = {&data, 0, 0};
    D3D11_BUFFER_DESC bd = {sizeof(data),
                            D3D11_USAGE_IMMUTABLE,
                            D3D11_BIND_CONSTANT_BUFFER,
                            0,
                            0,
                            0};
    Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
    return SUCCEEDED(dev->CreateTexture2D(&td, &pixels, &texture)) &&
           SUCCEEDED(
               dev->CreateShaderResourceView(texture.Get(), nullptr, &field)) &&
           SUCCEEDED(dev->CreateBuffer(&bd, &cb, &constants));
  }
  bool prepare(ID3D11Device *dev, ID3D11RenderTargetView *rt) {
    Microsoft::WRL::ComPtr<ID3D11Resource> src;
    rt->GetResource(&src);
    Microsoft::WRL::ComPtr<ID3D11Texture2D> tex;
    if (FAILED(src.As(&tex)))
      return false;
    D3D11_TEXTURE2D_DESC td = {};
    tex->GetDesc(&td);
    D3D11_RENDER_TARGET_VIEW_DESC rd = {};
    rt->GetDesc(&rd);
    if (td.ArraySize != 1 || td.MipLevels != 1 || td.SampleDesc.Count != 1)
      return false;
    if (copy && sea && width == td.Width && height == td.Height &&
        format == rd.Format)
      return true;
    copy.Reset();
    sea.Reset();
    td.BindFlags = D3D11_BIND_SHADER_RESOURCE;
    td.MiscFlags = td.CPUAccessFlags = 0;
    td.Usage = D3D11_USAGE_DEFAULT;
    D3D11_SHADER_RESOURCE_VIEW_DESC sd = {};
    // Swap chains can expose an sRGB view over an UNORM backbuffer.
    // A standalone copy needs a typeless resource for the same view.
    if (rd.Format == DXGI_FORMAT_R8G8B8A8_UNORM_SRGB)
      td.Format = DXGI_FORMAT_R8G8B8A8_TYPELESS;
    if (rd.Format == DXGI_FORMAT_B8G8R8A8_UNORM_SRGB)
      td.Format = DXGI_FORMAT_B8G8R8A8_TYPELESS;
    sd.Format = rd.Format;
    sd.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
    sd.Texture2D.MipLevels = 1;
    width = td.Width;
    height = td.Height;
    format = rd.Format;
    return SUCCEEDED(dev->CreateTexture2D(&td, nullptr, &copy)) &&
           SUCCEEDED(dev->CreateShaderResourceView(copy.Get(), &sd, &sea));
  }
};
} // namespace sunlit
