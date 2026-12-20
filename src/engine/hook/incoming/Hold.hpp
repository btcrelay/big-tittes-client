#pragma once

#include <chrono>
#include <cstdint>

namespace bigtittes::engine::hook::impl::incoming {

// asked on the client thread for every server packet before its handler runs; true holds it. once no policy holds
// anymore the held packets reach their handlers in order, ahead of the packet that let them go
using Policy = bool (*)(int id, std::uintptr_t packet);

void add_policy(Policy policy);

// a timed hold: the packet waits until `until`, timed packets leave in order among themselves while packets nobody
// holds pass them by; `flush` first lets every held packet through. while a plain policy holds, timed deadlines wait
struct Delay {
    bool hold = false;
    bool flush = false;
    std::chrono::steady_clock::time_point until{};
};
using TimedPolicy = Delay (*)(int id, std::uintptr_t packet);

void add_timed_policy(TimedPolicy policy);

// Advances timed holds on the client thread even when the receive loop is idle.
void drain_timed(std::uintptr_t player);

}
