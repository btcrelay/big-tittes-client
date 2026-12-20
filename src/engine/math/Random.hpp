#pragma once

#include <random>

namespace bigtittes::engine::logic {

// one seeded engine per thread, shared by every module that jitters timings or aim
[[nodiscard]] inline std::mt19937& random_engine() {
    thread_local std::mt19937 engine{std::random_device{}()};
    return engine;
}

}
