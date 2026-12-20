#include "engine/sdk/actor/Status.hpp"

#include <atomic>
#include <chrono>
#include <mutex>
#include <utility>

namespace bigtittes::engine::sdk::actor {
namespace {

std::mutex mutex;
Status current;
std::atomic<float> yaw{0.0F};
std::atomic<long long> yaw_at{0};

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now().time_since_epoch())
        .count();
}

}

void publish_status(Status status) {
    std::lock_guard lock(mutex);
    current = std::move(status);
}

Status local_status() {
    std::lock_guard lock(mutex);
    return current;
}

void publish_yaw(float value) {
    yaw = value;
    yaw_at = now_ms();
}

bool in_world() {
    return yaw_at.load() != 0 && now_ms() - yaw_at.load() < 1000;
}

float local_yaw() {
    return yaw.load();
}

}
