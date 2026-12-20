#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class Freecam final : public Base {
public:
    Freecam();

    // blocks per second at full input
    [[nodiscard]] float horizontal_speed() const;
    [[nodiscard]] float vertical_speed() const;

private:
    setting::Number horizontal_speed_{*this, "speed", "Speed", 3.0, 1.0, 5.0, 0.1};
    setting::Number vertical_speed_{*this, "vertical_speed", "Vertical Speed", 3.0, 1.0, 5.0, 0.1};
};

}
