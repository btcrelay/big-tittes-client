#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>

namespace bigtittes::client::feature::impl::player {

class BackTrack final : public Base {
public:
    // the target's server-side box as the game thread last stepped it: the tick before and this tick
    struct Shown {
        std::array<float, 3> previous_low{};
        std::array<float, 3> previous_high{};
        std::array<float, 3> low{};
        std::array<float, 3> high{};
        std::uintptr_t actor = 0;
        std::array<float, 3> live_center{};
        std::chrono::steady_clock::time_point sampled_at{};
        std::chrono::steady_clock::time_point visible_until{};
    };

    struct Silhouette {
        std::uintptr_t actor;
        std::array<float, 3> live_center;
        std::array<float, 3> server_center;
    };

    BackTrack();

    void render() override;
    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] double latency() const {
        return latency_.random();
    }
    [[nodiscard]] double target_distance() const {
        return target_distance_.value();
    }
    [[nodiscard]] double cooldown() const {
        return cooldown_.value();
    }
    void publish(std::optional<Shown> shown);
    [[nodiscard]] std::optional<Silhouette> silhouette() const;
    [[nodiscard]] bool outlines(std::uintptr_t actor) const;

protected:
    void on_disable() override;

private:
    setting::Range latency_{*this, "latency", "Latency", 50.0, 100.0, 0.0, 500.0, 1.0};
    setting::Number target_distance_{*this, "target_distance", "Target distance", 0.0, 0.0, 8.0, 0.1, " m"};
    setting::Number cooldown_{*this, "cooldown", "Cooldown", 0.0, 0.0, 1000.0, 10.0, " ms"};
    setting::Boolean render_server_position_{*this, "render_server_pos", "Render server pos", true};
#ifdef _WIN32
    setting::Mode render_style_{*this, "render_style", "Style", {"Box", "Outline"}};
#endif
    setting::Color color_{*this, "color", "Color", {5.0F / 255.0F, 134.0F / 255.0F, 105.0F / 255.0F, 100.0F / 255.0F}};

    mutable std::mutex mutex_;
    std::optional<Shown> shown_;
    bool outline_ = false;
    std::atomic<std::uintptr_t> outline_actor_{0};
};

}
