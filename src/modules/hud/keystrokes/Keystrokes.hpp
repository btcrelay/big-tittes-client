#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"

namespace bigtittes::client::feature::impl::overlay {

class Keystrokes final : public Base {
public:
    Keystrokes();

    [[nodiscard]] bool arrows() const {
        return key_style_.index() == 1;
    }
    [[nodiscard]] bool mouse_icons() const {
        return mouse_style_.index() == 1;
    }
    [[nodiscard]] bool show_spacebar() const {
        return show_spacebar_.value();
    }
    [[nodiscard]] bool show_cps_only() const {
        return show_cps_only_.value();
    }
    [[nodiscard]] bool background() const {
        return background_.value();
    }

private:
    setting::Mode key_style_{*this, "key_style", "Key Style", {"Keyboard", "Arrow"}};
    setting::Mode mouse_style_{*this, "mouse_style", "Mouse Style", {"Button", "Icon"}};
    setting::Boolean show_spacebar_{*this, "show_spacebar", "Show Spacebar", true};
    setting::Boolean show_cps_only_{*this, "show_cps_only", "Show CPS Only", false};
    setting::Boolean background_{*this, "background", "Render background", true};
};

}
