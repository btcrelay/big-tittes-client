#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::player {

class AntiFireball final : public Base {
public:
    AntiFireball();

    [[nodiscard]] double angle_limit() const {
        return angle_limit_.value();
    }
    [[nodiscard]] double aim_speed() const {
        return aim_speed_.value();
    }
    [[nodiscard]] bool stop_movement() const {
        return stop_movement_.value();
    }
    [[nodiscard]] bool move_on_finish() const {
        return stop_movement_.value() && move_on_finish_.value();
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }

private:
    setting::Number angle_limit_{*this, "angle_limit", "Angle limit", 45.0, 1.0, 180.0, 5.0};
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 9.0, 1.0, 10.0, 0.1};
    setting::Boolean stop_movement_{*this, "stop_movement", "Stop movement", false};
    setting::Boolean move_on_finish_{*this, "move_on_finish", "Move on finish", false};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", false};
};

}
