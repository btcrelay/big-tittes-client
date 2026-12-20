#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Number.hpp"

#include <string>

namespace bigtittes::client::feature::impl::combat {

class InfiniteAura final : public Base {
public:
    InfiniteAura();

    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }
    [[nodiscard]] int cps() const {
        return static_cast<int>(cps_.value());
    }
    [[nodiscard]] double reach() const {
        return reach_.value();
    }
    [[nodiscard]] bool aim() const {
        return aim_.value();
    }
    [[nodiscard]] bool silent_aim() const {
        return aim_.value() && silent_aim_.value();
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    TargetFilter target_filter_{*this};
    setting::Number cps_{*this, "cps", "CPS", 8.0, 1.0, 255.0, 1.0};
    setting::Number reach_{*this, "reach", "Reach (minimum 20)", 20.0, 20.0, 10000.0, 1.0};
    setting::Boolean aim_{*this, "aim", "Aim", true};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", true};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {"swords"}};
};

}
