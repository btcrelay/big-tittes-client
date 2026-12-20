#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"

namespace bigtittes::client::feature::impl::overlay {

class ArmorStatus final : public Base {
public:
    ArmorStatus();

    [[nodiscard]] bool compact() const {
        return compact_.value();
    }
    [[nodiscard]] bool background() const {
        return background_.value();
    }

private:
    setting::Boolean compact_{*this, "compact", "Compact", false};
    setting::Boolean background_{*this, "background", "Render background", true};
};

}
