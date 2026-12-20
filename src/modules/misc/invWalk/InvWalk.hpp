#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::misc {

class InvWalk final : public Base {
public:
    InvWalk();

    [[nodiscard]] bool inventory_only() const {
        return inventory_only_.value();
    }
    [[nodiscard]] bool sneak() const {
        return sneak_.value();
    }
    [[nodiscard]] bool rotate() const {
        return rotate_.value();
    }

private:
    setting::Boolean inventory_only_{*this, "inventory_only", "Inventory Only", false};
    setting::Boolean sneak_{*this, "sneak", "Sneak", false};
    setting::Boolean rotate_{*this, "rotate", "Rotate", false};
};

}
