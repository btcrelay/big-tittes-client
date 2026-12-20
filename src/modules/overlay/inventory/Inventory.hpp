#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::overlay {

class Inventory final : public Base {
public:
    Inventory();

    [[nodiscard]] bool background() const {
        return background_.value();
    }
    [[nodiscard]] bool show_hotbar() const {
        return show_hotbar_.value();
    }

private:
    setting::Boolean background_{*this, "background", "Render Background", true};
    setting::Boolean show_hotbar_{*this, "show_hotbar", "Show Hotbar", false};
};

}
