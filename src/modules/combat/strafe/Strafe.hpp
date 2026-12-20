#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::combat {

class Strafe final : public Base {
public:
    Strafe();

    [[nodiscard]] double distance() const {
        return distance_.value();
    }
    [[nodiscard]] double speed() const {
        return speed_.value();
    }
    [[nodiscard]] double target_min_angle() const {
        return target_min_angle_.value();
    }
    [[nodiscard]] double self_min_angle() const {
        return self_min_angle_.value();
    }

private:
    setting::Number distance_{*this, "distance", "Distance", 3.3, 0.1, 6.0, 0.1};
    setting::Number speed_{*this, "speed", "Speed", 0.5, 0.1, 1.0, 0.1};
    setting::Number target_min_angle_{*this, "target_min_angle", "Target minimum angle", 120.0, 1.0, 360.0, 1.0};
    setting::Number self_min_angle_{*this, "self_min_angle", "Your minimum angle", 90.0, 1.0, 360.0, 1.0};
};

}
