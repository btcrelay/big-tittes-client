#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Number.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <unordered_map>

namespace bigtittes::client::feature::impl::visual {

class NewChunks final : public Base {
public:
    NewChunks();

    void render() override;
    // a chunk where liquid just flowed for the first time; game thread
    void mark(int chunk_x, int chunk_z);
    void clear();
    // samples the ground under chunks still missing it, a few per call; game thread
    void settle(std::uintptr_t player);

    // ground height on a 5 x 5 grid over the chunk, every 4 blocks, so the drawing lies on the terrain
    static constexpr int kSamples = 5;

protected:
    void on_disable() override;

private:
    static std::uint64_t key(int x, int z) {
        return (static_cast<std::uint64_t>(static_cast<std::uint32_t>(x)) << 32) | static_cast<std::uint32_t>(z);
    }

    setting::Color color_{*this, "color", "Color", {1.0F, 0.2F, 0.2F, 0.25F}};
    setting::Number distance_{*this, "distance", "Distance", 16.0, 4.0, 64.0, 1.0};

    std::mutex mutex_;
    struct Chunk {
        std::array<float, kSamples * kSamples> ground{};
        bool settled = false;
    };
    std::unordered_map<std::uint64_t, Chunk> chunks_;
};

}
