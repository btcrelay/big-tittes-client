#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "rendering/world/Humanoid.hpp"

#include <chrono>
#include <cstdint>
#include <mutex>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class Cosmetics final : public Base {
public:
    struct Shown : rendering::world::humanoid::Pose {
        std::uint32_t identifier = 0;
        bool self = false;
        float position[3]{};
        float previous[3]{};
        float low[3]{};
        float high[3]{};
    };

    Cosmetics();
    void render() override;
    void publish(std::uintptr_t world, std::vector<Shown> players);
    [[nodiscard]] bool show_players() const {
        return players_.value();
    }

private:
    using Clock = std::chrono::steady_clock;

    void on_disable() override;
    void reset();

    setting::Boolean halo_{*this, "halo", "Halo", true};
    setting::Boolean wings_{*this, "wings", "Wings", true};
    setting::Boolean cape_{*this, "cape", "Cape", false};
    setting::Boolean crown_{*this, "crown", "Crown", false};
    setting::Boolean sparkles_{*this, "sparkles", "Sparkles", true};
    setting::Boolean horns_{*this, "horns", "Horns", false};
    setting::Boolean ears_{*this, "ears", "Cat Ears", false};
    setting::Boolean orbs_{*this, "orbs", "Orbs", false};
    setting::Boolean jetpack_{*this, "jetpack", "Jetpack", false};
    setting::Boolean tail_{*this, "tail", "Dragon Tail", false};
    setting::Color color_{*this, "color", "Color", {0.72F, 0.42F, 1.0F, 1.0F}};
    setting::Color accent_{*this, "accent", "Accent", {0.30F, 0.86F, 1.0F, 1.0F}};
    setting::Mode mode_{*this, "style", "Style", {"Gradient", "Solid", "Rainbow"}, 0};
    setting::Number scale_{*this, "scale", "Scale", 1.0, 0.5, 2.0, 0.05, "x"};
    setting::Boolean players_{*this, "players", "Players", false};
    setting::Boolean glow_{*this, "glow", "Glow", true};

    std::mutex mutex_;
    std::uintptr_t world_ = 0;
    Clock::time_point received_;
    std::vector<Shown> players_shown_;
};

}
