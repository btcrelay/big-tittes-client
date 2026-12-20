#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::overlay {

class PotionStatus final : public Base {
public:
    PotionStatus();

    [[nodiscard]] bool show_positive() const {
        return show_positive_.value();
    }
    [[nodiscard]] bool show_negative() const {
        return show_negative_.value();
    }
    [[nodiscard]] bool background() const {
        return background_.value();
    }

private:
    setting::Boolean show_positive_{*this, "show_positive", "Show Positive Effects", true};
    setting::Boolean show_negative_{*this, "show_negative", "Show Negative Effects", true};
    setting::Boolean background_{*this, "background", "Render background", true};
};

}
