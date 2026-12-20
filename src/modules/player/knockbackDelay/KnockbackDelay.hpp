#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <atomic>

namespace bigtittes::client::feature::impl::player {

class KnockbackDelay final : public Base {
public:
    KnockbackDelay();

    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] double chance() const {
        return chance_.value();
    }
    [[nodiscard]] double air_delay() const {
        return air_delay_.random();
    }
    [[nodiscard]] double ground_delay() const {
        return ground_delay_.random();
    }
    [[nodiscard]] bool water_check() const {
        return water_check_.value();
    }
    void set_holding(bool holding) {
        holding_ = holding;
    }

private:
    setting::Number chance_{*this, "chance", "Chance", 40.0, 0.0, 100.0, 1.0, "%"};
    setting::Range air_delay_{*this, "air_delay", "Air delay", 50.0, 100.0, 0.0, 500.0, 1.0};
    setting::Range ground_delay_{*this, "ground_delay", "Ground delay", 200.0, 250.0, 0.0, 500.0, 1.0};
    setting::Boolean water_check_{*this, "water_check", "Water check", false};
    std::atomic_bool holding_ = false;
};

}
