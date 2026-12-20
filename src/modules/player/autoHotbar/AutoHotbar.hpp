#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Hotbar.hpp"

#include <string>

namespace bigtittes::client::feature::impl::player {

class AutoHotbar final : public Base {
public:
    AutoHotbar();

    [[nodiscard]] bool on_key() const {
        return activation_.index() == 0;
    }
    [[nodiscard]] bool open_inventory() const {
        return open_inventory_.visible() && open_inventory_.value();
    }
    [[nodiscard]] double delay() const {
        return delay_.value();
    }
    // the selected layout's item for each hotbar slot; an empty rule leaves the slot alone
    [[nodiscard]] client::feature::setting::Hotbar::Layout layout() const {
        return hotbar_.active();
    }

private:
    setting::Mode activation_{*this, "activation", "Activation", {"On Key", "Toggle"}};
    setting::Boolean open_inventory_{*this, "open_inventory", "Open Inventory", true};
    setting::Number delay_{*this, "delay", "Delay", 110.0, 0.0, 300.0, 1.0};
    setting::Hotbar hotbar_{*this, "hotbar", "Hotbar"};
};

}
