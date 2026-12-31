#pragma once
#include <atomic>
namespace sunlit {
// The local SPFloodLabV1 bridge rejects out-of-range plots on older servers.
// Keep this independent of the flood selection, timer and reset command.
enum State { Stock=2400, Pending, On, Failed };
inline std::atomic<int>& state() {
    static std::atomic<int> value{Stock};
    return value;
}
inline std::atomic<int>& riverState() {
    static std::atomic<int> value{Stock};
    return value;
}
inline int riverCommand(int op) {
    if (op==1) riverState().store(Pending);
    if (op==0) riverState().store(Stock);
    return riverState().load();
}
inline std::atomic<int>& freshState() {
    static std::atomic<int> value{Stock};
    return value;
}
inline int freshCommand(int op) {
    if(op==1) freshState().store(Pending);
    if(op==0) freshState().store(Stock);
    return freshState().load();
}
inline int command(int op) {
    if (op==1) state().store(Pending);
    if (op==0) state().store(Stock);
    return state().load();
}
}
