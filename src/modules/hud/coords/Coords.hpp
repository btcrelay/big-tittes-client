#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"

namespace bigtittes::client::feature::impl::overlay {

class Coords final : public Base {
public:
    Coords();

    [[nodiscard]] bool vertical() const {
        return display_type_.index() == 1;
    }
    [[nodiscard]] bool background() const {
        return background_.value();
    }

private:
    setting::Mode display_type_{*this, "display_type", "Display Type", {"Horizontal", "Vertical"}};
    setting::Boolean background_{*this, "background", "Render background", true};
};

}
