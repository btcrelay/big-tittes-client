#include "engine/sdk/world/TimeOfDay.hpp"

#include <atomic>
#include <cmath>

namespace bigtittes::engine::sdk::world {
namespace {

std::atomic<float> latest{0.0F};

}

float time_of_day() {
    return latest.load(std::memory_order_relaxed);
}

void set_time_of_day(float value) {
    if (std::isfinite(value))
        latest.store(value - std::floor(value), std::memory_order_relaxed);
}

}
