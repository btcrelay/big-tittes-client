#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <string>

namespace bigtittes::client::feature::impl::misc {

class AutoPearl final : public Base {
public:
    AutoPearl();

    [[nodiscard]] bool on_bind() const {
        return mode_.index() == 0;
    }
    [[nodiscard]] float aim_speed() const {
        return static_cast<float>(aim_speed_.value());
    }
    [[nodiscard]] double angle_limit() const {
        return angle_limit_.value();
    }
    [[nodiscard]] float min_health() const {
        return static_cast<float>(min_health_.value());
    }
    [[nodiscard]] double distance_limit() const {
        return distance_limit_.value();
    }
    [[nodiscard]] bool vertical_check() const {
        return vertical_check_.value();
    }
    [[nodiscard]] double cooldown() const {
        return cooldown_.value();
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"On bind", "Aggro"}};
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 5.0, 0.1, 15.0, 0.5};
    setting::Number angle_limit_{*this, "angle_limit", "Angle limit", 180.0, 30.0, 360.0, 5.0};
    setting::Number min_health_{*this, "min_health", "Min health", 5.0, 1.0, 20.0, 1.0, "HP"};
    setting::Number distance_limit_{*this, "distance_limit", "Distance limit", 6.0, 0.0, 10.0, 0.1, "m"};
    setting::Boolean vertical_check_{*this, "vertical_check", "Vertical check", false};
    setting::Number cooldown_{*this, "pearl_cooldown", "Pearl cooldown", 1.0, 0.0, 15.0, 0.1, "sec"};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", false};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", true};
    setting::List allowed_items_{*this, "allowed_items", "Allowed items", {"swords", "ender_pearl", "hand"}};
};

}
