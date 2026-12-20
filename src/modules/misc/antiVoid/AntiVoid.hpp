#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class AntiVoid final : public Base {
public:
    AntiVoid();

    [[nodiscard]] bool speed_check() const {
        return speed_check_.value();
    }
    [[nodiscard]] double fall_distance() const {
        return fall_distance_.value();
    }

private:
    setting::Boolean speed_check_{*this, "speed_check", "Speed Check", false};
    setting::Number fall_distance_{*this, "fall_dist", "Fall Dist", 2.0, 0.1, 5.0, 0.1, "m"};
};

}
