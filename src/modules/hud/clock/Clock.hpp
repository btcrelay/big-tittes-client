#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"

namespace bigtittes::client::feature::impl::overlay {

class Clock final : public Base {
public:
    Clock();

    [[nodiscard]] bool digital() const {
        return clock_type_.index() == 1;
    }
    [[nodiscard]] bool show_date() const {
        return show_date_.value();
    }
    [[nodiscard]] bool use_24_hour() const {
        return use_24_hour_.value();
    }
    [[nodiscard]] bool background() const {
        return background_.value();
    }

private:
    setting::Mode clock_type_{*this, "clock_type", "Clock Type", {"Analog", "Digital"}};
    setting::Boolean show_date_{*this, "show_date", "Show date", true};
    setting::Boolean use_24_hour_{*this, "use_24_hour", "24 Hour Time", false};
    setting::Boolean background_{*this, "background", "Render background", true};
};

}
