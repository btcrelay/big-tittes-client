#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"
#include "modules/setting/List.hpp"

namespace bigtittes::client::feature::impl::combat {

class Triggerbot final : public Base {
public:
    Triggerbot();

    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }
    [[nodiscard]] double extra_delay_ticks() const {
        return timing(extra_delay_);
    }
    [[nodiscard]] double mouse_over_delay() const {
        return timing(mouse_over_delay_);
    }
    [[nodiscard]] bool require_mouse_down() const {
        return require_mouse_down_.value();
    }
    [[nodiscard]] bool ignore_activation_click() const {
        return ignore_activation_click_.value();
    }
    [[nodiscard]] bool air_crits() const {
        return air_crits_.value();
    }
    [[nodiscard]] bool select_first_hit() const {
        return select_first_hit_.value();
    }
    [[nodiscard]] double target_miss_chance() const {
        return target_miss_chance_.value();
    }
    [[nodiscard]] double early_hit_chance() const {
        return early_hit_chance_.value();
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    [[nodiscard]] double timing(const setting::Range& setting) const {
        return randomization_.value() ? setting.random() : (setting.low() + setting.high()) * 0.5;
    }

    TargetFilter target_filter_{*this};
    setting::Range extra_delay_{*this, "extra_delay", "Extra delay", 0.0, 0.0, -20.0, 20.0, 0.1};
    setting::Range mouse_over_delay_{*this, "mouse_over_delay", "Mouse over delay", 0.0, 0.0, 0.0, 200.0, 10.0};
    setting::Boolean randomization_{*this, "randomization", "Randomization", true};
    setting::Boolean require_mouse_down_{*this, "require_mouse_down", "Require mouse down", false};
    setting::Boolean ignore_activation_click_{*this, "ignore_activation_click", "Ignore activation click", false};
    setting::Boolean air_crits_{*this, "air_crits", "Air crits", false};
    setting::Boolean select_first_hit_{*this, "select_first_hit", "Select first hit", false};
    setting::Number target_miss_chance_{*this, "target_miss_chance", "Target miss chance", 0.0, 0.0, 100.0, 1.0, "%"};
    setting::Number early_hit_chance_{*this, "early_hit_chance", "Early hit chance", 0.0, 0.0, 100.0, 1.0, "%"};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {}};
};

}
