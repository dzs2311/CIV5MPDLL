#include "../src/render/flood/solver.h"
#include <cassert>
#include <cstdio>
int main() {
  using namespace floodlab;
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
  puts("flood solver OK");
}
