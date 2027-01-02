#pragma once
#include <atomic>
namespace spguard {
inline std::atomic<int>& improvement() {
    static std::atomic<int> id{-1};
    return id;
}
}
