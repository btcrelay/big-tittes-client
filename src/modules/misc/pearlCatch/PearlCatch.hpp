#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class PearlCatch final : public Base {
public:
    PearlCatch();

    [[nodiscard]] bool current_aim() const {
        return aim_mode_.index() == 1;
    }
    [[nodiscard]] float aim_speed() const {
        return static_cast<float>(aim_speed_.value());
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }
    [[nodiscard]] int charge_delay() const {
        return static_cast<int>(charge_delay_.value());
    }
    [[nodiscard]] bool notifications() const { return notifications_.value(); }

private:
    setting::Mode aim_mode_{*this, "aim_mode", "Aim mode", {"Upward", "Current aim"}};
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 10.0, 1.0, 10.0, 0.1};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", true};
    setting::Number charge_delay_{*this, "charge_delay", "Charge delay", 0.0, 0.0, 10.0, 1.0, " ticks"};
    setting::Boolean notifications_{*this, "notifications", "Notifications", false};
};

}
