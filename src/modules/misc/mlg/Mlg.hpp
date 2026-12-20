#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

namespace bigtittes::client::feature::impl::misc {

class Mlg final : public Base {
public:
    Mlg();

    [[nodiscard]] bool use_buckets() const {
        return use_buckets_.value();
    }
    [[nodiscard]] bool pick_up_water() const {
        return use_buckets_.value() && pick_up_water_.value();
    }
    [[nodiscard]] bool use_cobwebs() const {
        return use_cobwebs_.value();
    }
    [[nodiscard]] bool check_inventory() const {
        return check_inventory_.value();
    }
    [[nodiscard]] double click_delay() const {
        return click_delay_.random();
    }
    [[nodiscard]] double click_delay_max() const {
        return click_delay_.high();
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }
    [[nodiscard]] float aim_speed() const {
        return static_cast<float>(aim_speed_.value());
    }
    [[nodiscard]] bool on_lethal_fall() const {
        return on_lethal_fall_.value();
    }
    [[nodiscard]] bool on_x_damage() const {
        return on_x_damage_.value();
    }
    [[nodiscard]] double health() const {
        return health_.value();
    }

private:
    setting::Boolean use_buckets_{*this, "use_buckets", "Use buckets", true};
    setting::Boolean pick_up_water_{*this, "pick_up_water", "Pick up water", false};
    setting::Boolean use_cobwebs_{*this, "use_cobwebs", "Use cobwebs", true};
    setting::Boolean check_inventory_{*this, "check_inventory", "Check inventory", true};
    setting::Range click_delay_{*this, "click_delay", "Click Delay", 75.0, 125.0, 50.0, 200.0, 5.0};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", false};
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 5.0, 5.0, 15.0, 0.5};
    setting::Boolean on_lethal_fall_{*this, "on_lethal_fall", "On lethal fall", true};
    setting::Boolean on_x_damage_{*this, "on_x_damage", "On at least X damage", false};
    setting::Number health_{*this, "health", "Health", 5.0, 1.0, 20.0, 1.0};
};

}
