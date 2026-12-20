#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"

#include <random>

namespace bigtittes::client::feature::impl::combat {

class HitSelect final : public Base {
public:
    HitSelect();

    [[nodiscard]] std::string simple_suffix() const override;
    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] bool active_mode() const {
        return mode_.index() == 1;
    }
    [[nodiscard]] bool prefers_knockback_reduction() const {
        return preference_.index() == 0;
    }
    // rolled per decision against the chance setting
    [[nodiscard]] bool should_trigger() const;

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Pause", "Active"}};
    setting::Mode preference_{*this, "preference", "Preference", {"KB reduction", "Critical hits"}};
    setting::Number chance_{*this, "chance", "Chance", 90.0, 0.0, 100.0, 1.0, "%"};
};

}
