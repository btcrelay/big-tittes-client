#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::movement {

class Fly final : public Base {
public:
    Fly();

    [[nodiscard]] std::string simple_suffix() const override;
    [[nodiscard]] bool bds() const {
        return mode_.index() == 1;
    }
    [[nodiscard]] double speed() const {
        return speed_.value();
    }
    [[nodiscard]] double vertical_speed() const {
        return vertical_speed_.value();
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Motion", "BDS"}};
    setting::Number speed_{*this, "speed", "Speed", 0.5, 0.1, 5.0, 0.1};
    setting::Number vertical_speed_{*this, "vertical_speed", "Vertical Speed", 0.2, 0.1, 5.0, 0.1};
};

}
