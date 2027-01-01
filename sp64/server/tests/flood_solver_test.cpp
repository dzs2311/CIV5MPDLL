#include "../src/render/flood/drawdown.h"
#include "../src/render/flood/solver.h"
#include "../src/render/flood/wave.h"
#include <cassert>
#include <cstdio>
int main() {
  using namespace floodlab;
  std::vector<Sample> shoreGrid(121, Sample{0, 0, .3f, .3f, 0});
  for (auto &c : shoreGrid)
    c.stage = 1.f;
  std::vector<float> distances;
  shoreDistance(shoreGrid, 11, distances);
  assert(distances[60] == 5.f && distances[11] == 0.f);
  shoreGrid[60].stage = 0;
  shoreDistance(shoreGrid, 11, distances);
  assert(distances[60] == 0 && distances[59] == 1 && distances[71] == 1);
  assert(distances[48] > 1.4f && distances[72] < 1.42f && distances[72] > 1.4f);
  // Dry ridge, overtopping, drawdown, fog and one-way discharge.
  std::vector<Sample> plain(81, Sample{0, 0, .1f, .1f, 0});
  for (int y = 0; y < 9; ++y)
    plain[y * 9 + 4].ground = 1.1f;
  spreadCrest(plain, 9, {{37, 100}});
  assert(plain[37].stage > plain[38].stage &&
         plain[38].stage > plain[39].stage);
  assert(plain[41].stage == 0 && plain[44].stage == 0);
  spreadCrest(plain, 9, {{37, 160}});
  assert(plain[41].stage > 1.1f && plain[44].stage < plain[41].stage);
  spreadCrest(plain, 9, {{37, 90}});
  assert(plain[41].stage == 0);
  for (int y = 0; y < 9; ++y)
    plain[y * 9 + 4].plot = -1;
  spreadCrest(plain, 9, {{37, 200}});
  assert(plain[41].stage == 0);
  for (int y = 0; y < 9; ++y) {
    plain[y * 9 + 4].plot = 0;
    plain[y * 9 + 4].offshore = 1;
  }
  spreadCrest(plain, 9, {{37, 200}});
  assert(plain[40].stage > 0 && plain[41].stage == 0);
  spreadCrest(plain, 9, {});
  for (const auto &cell : plain)
    assert(cell.stage == 0);
  plain[1].plot = plain[9].plot = -1;
  spreadCrest(plain, 9, {{0, 200}});
  assert(plain[10].stage == 0);
  struct Section {
    struct {
      float x, y;
    } centre;
  };
  const std::vector<Section> bend = {
      {{0, 0}}, {{60, 0}}, {{60, 40}}, {{60, 80}}, {{0, 80}}};
  WaveRoute route;
  route.trace(bend, 2, 100);
  assert(route.band(0, 0) == 0 && route.band(60, 40) == 20);
  assert(route.band(0, 80) == 40 && route.band(30, 80) == 34);
  for (unsigned i = 0; i < WaveRoute::bands; ++i) {
    int delay = 25 * int(i);
    assert(WaveRoute::height(delay, 200, i) == 0);
    assert(WaveRoute::height(delay + 500, 200, i) == 200);
    assert(WaveRoute::height(delay + 1200, 200, i) == 0);
  }
  std::vector<Sample> v(49, Sample{0, 0, .5f, 1000, 1});
  for (int y = 0; y < 7; ++y)
    v[y * 7 + 3].ground = 2;
  v[21].ground = -1;
  v[27].ground = -2;
  propagate(v, 7, {21});
  assert(v[22].threshold == .5f && v[23].threshold > .5f);
  assert(v[27].threshold >= 2 && v[27].threshold < 3);
  for (auto &c : v)
    c.threshold = 1000;
  for (int y = 0; y < 7; ++y)
    v[y * 7 + 3].plot = -1;
  propagate(v, 7, {21});
  assert(v[27].threshold == 1000);
  // A flooded river can tint the sea without reaching the opposite bank.
  std::vector<Sample> coast(41 * 41, Sample{0, 0, -1, 1000, 1});
  for (int i = 0; i < 41 * 41; ++i) {
    if (i % 41 > 4 && i % 41 < 36)
      coast[i].offshore = 1;
    if (i / 41 == 8)
      coast[i].plot = -1;
  }
  int row = 20 * 41;
  propagate(coast, 41, {row + 3, row + 10});
  finishSurface(coast, 41);
  assert(coast[row + 5].offshore == 1 && coast[row + 5].threshold > 0);
  assert(coast[row + 16].threshold > coast[row + 5].threshold);
  assert(coast[row + 29].threshold == 1000 &&
         coast[row + 36].threshold == 1000);
  assert(coast[8 * 41 + 5].threshold == 1000 && coast[9 * 41 + 5].edge == 1);
  assert(coast[row + 10].edge > coast[row + 5].edge);
  Drawdown soil;
  float bands[252] = {};
  assert(!soil.sample(160, 100, bands));
  assert(soil.sample(90, 200, bands) && bands[91] == 1 && bands[90] == 0 &&
         bands[161] == 0);
  assert(soil.sample(0, 6200, bands) && bands[91] == .5f && bands[90] == 1);
  assert(soil.sample(80, 6500, bands) && bands[80] == 0);
  assert(soil.sample(0, 12200, bands) && bands[91] == 0 && bands[80] == 1);
  assert(!soil.sample(0, 24200, bands));
  puts("flood solver + drawdown OK");
}
