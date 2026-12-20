#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::misc {

class AutoTool final : public Base {
public:
    AutoTool();

    [[nodiscard]] double swap_to_delay() const {
        return swap_to_delay_.value();
    }
    [[nodiscard]] bool swap_weapon() const {
        return swap_weapon_.value();
    }
    [[nodiscard]] bool instant_swap() const {
        return instant_swap_.value();
    }
    [[nodiscard]] bool swap_back() const {
        return swap_back_.value();
    }
    [[nodiscard]] double swap_back_delay() const {
        return swap_back_delay_.value();
    }
    [[nodiscard]] bool require_mouse_down() const {
        return require_mouse_down_.value();
    }
    [[nodiscard]] bool only_while_sneaking() const {
        return only_while_sneaking_.value();
    }

private:
    setting::Number swap_to_delay_{*this, "swap_to_delay", "Swap to delay", 50.0, 0.0, 500.0, 50.0, "ms"};
    setting::Boolean swap_weapon_{*this, "swap_weapon", "Swap weapon", true};
    setting::Boolean instant_swap_{*this, "instant_swap", "Instant swap", true};
    setting::Boolean swap_back_{*this, "swap_back", "Swap back", false};
    setting::Number swap_back_delay_{*this, "swap_back_delay", "Swap back delay", 350.0, 50.0, 1000.0, 50.0, "ms"};
    setting::Boolean require_mouse_down_{*this, "require_mouse_down", "Require mouse down", true};
    setting::Boolean only_while_sneaking_{*this, "only_while_sneaking", "Only while sneaking", false};
};

}
