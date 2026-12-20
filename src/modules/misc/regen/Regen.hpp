#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

// the hive: breaking redstone ore gives absorption, up to 5 hearts. mines the nearest ore in reach until topped up
class Regen final : public Base {
public:
    Regen();

    [[nodiscard]] bool legit() const {
        return mode_.index() == 0;
    }
    [[nodiscard]] bool through_walls() const {
        return !legit() && through_walls_.value();
    }
    // absorption and health limits in half hearts, the attribute's own unit
    [[nodiscard]] float stop_absorption() const {
        return static_cast<float>(stop_absorption_.value() * 2.0);
    }
    [[nodiscard]] float below_health() const {
        return static_cast<float>(below_health_.value() * 2.0);
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Legit", "Normal"}};
    setting::Boolean through_walls_{*this, "through_walls", "Through Walls", false};
    setting::Number stop_absorption_{*this, "stop_absorption", "Stop At Absorption", 5.0, 0.5, 10.0, 0.5};
    setting::Number below_health_{*this, "below_health", "Below Health", 10.0, 0.5, 10.0, 0.5};
};

}
