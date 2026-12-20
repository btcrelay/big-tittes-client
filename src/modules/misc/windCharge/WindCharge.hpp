#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class WindCharge final : public Base {
public:
    WindCharge();

    [[nodiscard]] float aim_speed() const {
        return static_cast<float>(aim_speed_.value());
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }

private:
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 7.0, 1.0, 10.0, 0.1};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", true};
};

}
