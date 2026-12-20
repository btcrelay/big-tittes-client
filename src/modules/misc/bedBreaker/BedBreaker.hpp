#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "engine/sdk/actor/Inventory.hpp"

#include <imgui.h>

#include <array>
#include <chrono>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

namespace bigtittes::client::feature::impl::misc {

class BedBreaker final : public Base {
public:
    enum class Mode {
        normal,
        legit,
        aura,
    };

    struct Block {
        int x = 0;
        int y = 0;
        int z = 0;

        auto operator<=>(const Block&) const = default;
    };

    // one bed as the game thread last saw it
    struct Shown {
        Block bed;
        // where the click on the bed (or its cover) lands, once it has been aimed at
        std::optional<std::array<float, 3>> obstruction;
        // legit: the best tool for the cover block, drawn in the marker
        std::optional<engine::sdk::actor::HeldItem> tool;
    };

    BedBreaker();

    void render() override;
    [[nodiscard]] std::string simple_suffix() const override;

    [[nodiscard]] Mode mode() const {
        return static_cast<Mode>(mode_.index());
    }
    [[nodiscard]] bool aim() const {
        return aim_.value();
    }
    [[nodiscard]] bool silent_aim() const {
        return aim_.value() && silent_aim_.value();
    }

    void publish(std::vector<Shown> beds, float progress);
    // the bed whose marker sits in the middle of the screen, chosen by the last frame drawn
    [[nodiscard]] std::optional<Block> selected() const;

private:
    struct Marker {
        float visibility = 0.0F;
        bool inside_reticle = false;
        std::chrono::steady_clock::time_point animated_at{};
    };

    void draw_marker(ImDrawList* draw, const Shown& bed, bool selected, float progress, const float* eye,
                     Marker& marker);

    setting::Mode mode_{*this, "mode", "Mode", {"Normal", "Legit", "Aura"}};
    setting::Boolean aim_{*this, "aim", "Aim", true};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", true};

    mutable std::mutex mutex_;
    std::vector<Shown> beds_;
    float progress_ = 0.0F;
    std::optional<Block> selected_;
    std::map<Block, Marker> markers_;
};

}
