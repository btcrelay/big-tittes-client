#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Number.hpp"
#include "rendering/world/Humanoid.hpp"
#include "engine/sdk/world/PlayerList.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bigtittes::client::feature::impl::visual {

class Trails final : public Base {
public:
    struct Shown : rendering::world::humanoid::Pose {
        std::uint32_t identifier = 0;
        bool self = false;
        float position[3]{};
        float previous[3]{};
        float low[3]{};
        float high[3]{};
        std::shared_ptr<const engine::sdk::world::PlayerSkin> skin;
    };

    Trails();
    void render() override;
    void publish(std::uintptr_t world, std::vector<Shown> players);
    [[nodiscard]] bool show_self() const {
        return self_.value();
    }
    [[nodiscard]] bool show_players() const {
        return players_.value();
    }

private:
    using Clock = std::chrono::steady_clock;
    struct Ghost {
        std::uint32_t identifier = 0;
        bool self = false;
        float center[3]{};
        float corners[6][8][3]{};
        float outer[6][8][3]{};
        std::shared_ptr<const engine::sdk::world::PlayerSkin> skin;
        Clock::time_point born;
    };
    struct Track {
        std::array<float, 3> position{};
        Clock::time_point sampled;
    };

    void on_disable() override;
    void reset();

    setting::Color color_{*this, "color", "Color", {0.65F, 0.32F, 1.0F, 0.32F}};
    setting::Number lifetime_{*this, "lifetime", "Lifetime", 1.0, 0.2, 3.0, 0.1, "s"};
    setting::Number spacing_{*this, "spacing", "Spacing", 0.07, 0.03, 0.25, 0.01, "s"};
    setting::Boolean self_{*this, "self", "Self", true};
    setting::Boolean players_{*this, "players", "Players", false};
    setting::Boolean glow_{*this, "glow", "Glow", true};

    std::mutex mutex_;
    std::uintptr_t world_ = 0;
    Clock::time_point received_;
    std::vector<Shown> players_shown_;
    std::unordered_map<std::uint32_t, Track> tracks_;
    std::deque<Ghost> ghosts_;
    std::unordered_set<std::uint64_t> skin_textures_;
};

}
