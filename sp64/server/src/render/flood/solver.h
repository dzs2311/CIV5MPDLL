#pragma once
#include <algorithm>
#include <cmath>
#include <queue>
#include <vector>
namespace floodlab {
struct Sample {
  float x, y, ground, threshold;
  int plot;
  float edge = 0, offshore = 0, join = 1;
};
// Threshold is in world-height units relative to the chosen river section.
// Only connected cells are reached. Delay on level terrain gives the front a
// finite speed.
inline void propagate(std::vector<Sample> &cells, int side,
                      const std::vector<int> &seeds) {
  std::priority_queue<std::pair<float, int>> q;
  for (int i : seeds)
    if (cells[i].plot >= 0 && !cells[i].offshore &&
        cells[i].ground < cells[i].threshold) {
      cells[i].threshold = cells[i].ground;
      q.emplace(-cells[i].threshold, i);
    }
  while (!q.empty()) {
    const auto node = q.top();
    q.pop();
    const int i = node.second;
    if (-node.first > cells[i].threshold)
      continue;
    for (int j : {i - side, i + side, i - 1, i + 1}) {
      if (j < 0 || j >= side * side || std::abs(i % side - j % side) > 1)
        continue;
      auto &c = cells[j];
      if (c.plot < 0 || c.offshore)
        continue;
      float cost =
          (std::max)(c.ground, -node.first + (node.first > 0 ? 0.f : .011f));
      if (cost < c.threshold) {
        c.threshold = cost;
        q.emplace(-cost, j);
      }
    }
  }
}
// Separate, one-way transport. A sea sample can carry silt but cannot
// seed another land flood. Distances are in two-world-unit grid steps.
inline void finishSurface(std::vector<Sample> &cells, int side) {
  const int count = side * side;
  auto visit = [&](int i, auto fn) {
    for (int j : {i - side, i + side, i - 1, i + 1})
      if (j >= 0 && j < count && std::abs(i % side - j % side) <= 1)
        fn(j);
  };
  std::priority_queue<std::pair<float, int>> queue;
  for (int i = 0; i < count; ++i) {
    auto &a = cells[i];
    if (a.plot < 0 || !a.offshore)
      continue;
    a.offshore = 1000;
    visit(i, [&](int j) {
      const auto &bank = cells[j];
      if (bank.plot >= 0 && !bank.offshore && bank.threshold <= 2.5f) {
        a.threshold =
            (std::min)(a.threshold, (std::max)(0.f, bank.threshold) + .012f);
        a.offshore = 1;
      }
    });
    if (a.threshold <= 2.5f)
      queue.emplace(-a.threshold, i);
  }
  while (!queue.empty()) {
    auto node = queue.top();
    queue.pop();
    const auto &a = cells[node.second];
    if (-node.first > a.threshold || a.offshore >= 24)
      continue;
    visit(node.second, [&](int j) {
      auto &b = cells[j];
      if (b.plot < 0 || !b.offshore || b.threshold <= a.threshold + .012f)
        return;
      b.offshore = a.offshore + 1;
      b.threshold = a.threshold + .012f;
      queue.emplace(-b.threshold, j);
    });
  }
  // Feather even when an entire quad is omitted at a fog or terrain cut.
  std::queue<int> border;
  for (int i = 0; i < count; ++i) {
    auto &a = cells[i];
    a.edge = (a.plot < 0 || a.threshold > 2.5f || i < side ||
              i >= count - side || i % side == 0 || i % side == side - 1)
                 ? 0
                 : 8;
    if (!a.edge)
      border.push(i);
  }
  while (!border.empty()) {
    int i = border.front();
    border.pop();
    visit(i, [&](int j) {
      if (cells[j].edge > cells[i].edge + 1) {
        cells[j].edge = cells[i].edge + 1;
        border.push(j);
      }
    });
  }
}
} // namespace floodlab
