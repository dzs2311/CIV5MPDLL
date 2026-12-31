#pragma once
#include <algorithm>
#include <cmath>
#include <vector>

namespace floodlab {
// A 12 second local hydrograph travels through the selected reach in 10s.
// Distances follow the ordered main stem, even around a bend.
struct WaveRoute {
  enum : unsigned { bands = 41 };
  struct Point {
    float x, y, s;
  };
  std::vector<Point> line;
  size_t first = 0;
  float span = 1;
  bool contains(size_t i) const {
    return i >= first && i - first < line.size();
  }
  template <class Sections>
  void trace(const Sections &path, size_t anchor, float radius) {
    span = radius;
    std::vector<float> arc(path.size());
    for (size_t i = 1; i < path.size(); ++i) {
      auto a = path[i - 1].centre, b = path[i].centre;
      arc[i] = arc[i - 1] + std::hypot(b.x - a.x, b.y - a.y);
    }
    line.clear();
    first = anchor;
    while (first && arc[anchor] - arc[first] < radius)
      --first;
    for (size_t i = first; i < path.size(); ++i) {
      float s = arc[i] - arc[anchor];
      line.push_back({path[i].centre.x, path[i].centre.y, s});
      if (s >= radius)
        break;
    }
  }
  size_t band(float x, float y) const {
    float closest = 1e30f, along = 0;
    for (size_t i = 1; i < line.size(); ++i) {
      auto a = line[i - 1], b = line[i];
      float dx = b.x - a.x, dy = b.y - a.y;
      float t =
          (std::max)(0.f, (std::min)(1.f, ((x - a.x) * dx + (y - a.y) * dy) /
                                              (dx * dx + dy * dy + .00001f)));
      float u = x - a.x - t * dx, v = y - a.y - t * dy;
      if (u * u + v * v < closest) {
        closest = u * u + v * v;
        along = a.s + t * (b.s - a.s);
      }
    }
    return size_t(
        (std::max)(0L, (std::min)(40L, std::lround(20 + 20 * along / span))));
  }
  static int height(int tick, int peak, size_t band) {
    int t = tick - int(band) * 25;
    if (t <= 0 || t >= 1200)
      return 0;
    int weight = (std::min)(500, (std::min)(t, 1200 - t));
    return (peak * weight + 250) / 500;
  }
};
} // namespace floodlab
