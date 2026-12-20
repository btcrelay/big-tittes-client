#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class Timer final : public Base {
public:
    Timer();

    [[nodiscard]] float speed() const {
        return static_cast<float>(speed_.value());
    }

private:
    setting::Number speed_{*this, "speed", "Speed", 1.07, 0.1, 2.0, 0.01};
};

}
