#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Number.hpp"

#include <string>

namespace bigtittes::client::feature::impl::combat {

class TpAura final : public Base {
public:
    TpAura();

    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }
    [[nodiscard]] double distance() const {
        return distance_.value();
    }
    [[nodiscard]] int cps() const {
        return static_cast<int>(cps_.value());
    }
    [[nodiscard]] int height() const {
        return static_cast<int>(height_.value());
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    TargetFilter target_filter_{*this};
    setting::Number distance_{*this, "distance", "Distance", 1.5, 1.0, 6.0, 0.1};
    setting::Number cps_{*this, "cps", "CPS", 8.0, 1.0, 255.0, 1.0};
    setting::Number height_{*this, "height", "Height", 0.0, 0.0, 10.0, 1.0};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {"swords"}};
};

}
