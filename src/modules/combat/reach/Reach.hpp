#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <chrono>

namespace bigtittes::client::feature::impl::combat {

class Reach final : public Base {
public:
    static constexpr double vanilla_distance = 3.0;

    Reach();

    [[nodiscard]] std::string detailed_suffix() const override;

    struct Conditions {
        bool sprinting = true;
        bool in_water = false;
        bool level_with_target = true;
    };

    [[nodiscard]] double reach_distance();
    [[nodiscard]] double reach_distance(const Conditions& conditions);
    [[nodiscard]] double misplace_amount() const;
    [[nodiscard]] bool vertical_check() const;
    [[nodiscard]] double maximum_range() const;

private:
    [[nodiscard]] bool roll() const;
    [[nodiscard]] bool should_extend();

    setting::Range range_{*this, "range", "Range", 3.0, 3.1, 3.0, 10.0, 0.01};
    setting::Number chance_{*this, "chance", "Chance", 50.0, 0.0, 100.0, 1.0, "%"};
    setting::Mode chance_mode_{*this, "chance_mode", "Chance mode", {"Advanced", "Normal"}};
    setting::Boolean misplace_{*this, "misplace", "Misplace", false};
    setting::Boolean disadvantage_{*this, "disadvantage", "Disadvantage", false};
    setting::Boolean vertical_check_{*this, "vertical_check", "Vertical check", false};
    setting::Boolean only_sprinting_{*this, "only_sprinting", "Only while sprinting", false};
    setting::Boolean disable_in_water_{*this, "disable_in_water", "Disable in water", false};

    bool active_ = false;
    std::chrono::steady_clock::time_point rolled_at_{};
};

}
