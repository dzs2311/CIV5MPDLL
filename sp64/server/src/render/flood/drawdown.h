#pragma once
#include <algorithm>
#include <cstdint>
namespace floodlab {
// One clock per centimetre of preview rise (the UI uses 0.01 world units).
// A band starts drying only when the water crosses it on the way down.
struct Drawdown {
  static constexpr unsigned lifetime = 12000;
  unsigned exposed[251] = {};
  bool drying[251] = {};
  int previous = 0;
  bool sample(int rise, unsigned now, float *remaining) {
    bool any = false;
    for (int i = 1; i <= 250; ++i) {
      if (i <= rise) {
        drying[i] = false;
      } else if (i <= previous) {
        exposed[i] = now;
        drying[i] = true;
      }
      unsigned age = now - exposed[i];
      if (age >= lifetime)
        drying[i] = false;
      remaining[i] = drying[i] ? 1.f - float(age) / float(lifetime) : 0.f;
      any |= drying[i];
    }
    previous = rise;
    return any;
  }
};
} // namespace floodlab
