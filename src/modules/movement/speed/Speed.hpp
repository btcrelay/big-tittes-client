#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <string>

namespace bigtittes::client::feature::impl::movement {

class Speed final : public Base {
public:
    Speed();

    [[nodiscard]] std::string simple_suffix() const override;

    [[nodiscard]] bool bhop() const {
        return mode_.index() == 1;
    }
    [[nodiscard]] double speed() const {
        return speed_.value();
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Ground", "Bhop"}};
    setting::Number speed_{*this, "speed", "Speed", 0.5, 0.2, 2.0, 0.05};
};

}
