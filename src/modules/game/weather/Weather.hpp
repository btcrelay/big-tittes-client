#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"

namespace bigtittes::client::feature::impl::game {

class Weather final : public Base {
public:
    Weather();

    [[nodiscard]] bool raining() const {
        return weather_.index() == 1;
    }

private:
    setting::Mode weather_{*this, "weather", "Weather", {"Clear", "Raining"}};
};

}
