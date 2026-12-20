#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Number.hpp"

namespace bigtittes::client::feature::impl::combat {

class Velocity final : public Base {
public:
    struct Scale {
        double horizontal = 1.0;
        double vertical = 1.0;
    };

    struct Facing {
        bool player_facing_target = false;
        bool target_facing_player = false;
    };

    enum class Action { keep, scale, delay };

    Velocity();

    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] Action decide(Facing facing, Scale& scale);
    [[nodiscard]] Scale reduced();
    [[nodiscard]] int delay_ticks() const;
    [[nodiscard]] bool water_check() const;

private:
    [[nodiscard]] bool roll_chance() const;

    setting::Number chance_{*this, "chance", "Chance", 40.0, 0.0, 100.0, 1.0, "%"};
    setting::Number horizontal_{*this, "horizontal", "Horizontal", 90.0, 0.0, 100.0, 1.0, "%"};
    setting::Number vertical_{*this, "vertical", "Vertical", 100.0, 0.0, 100.0, 1.0, "%"};
    setting::Number ticks_{*this, "ticks", "Ticks", 1.0, 0.0, 10.0, 1.0};
    setting::Boolean kite_mode_{*this, "kite_mode", "Kite mode", false};
    setting::Number kite_horizontal_{*this, "kite_horizontal", "Kite horizontal", 120.0, 100.0, 300.0, 1.0, "%"};
    setting::Number kite_vertical_{*this, "kite_vertical", "Kite vertical", 120.0, 100.0, 300.0, 1.0, "%"};
    setting::Boolean always_kite_{*this, "always_kite", "Always Kite", false};
    setting::Boolean only_targeting_{*this, "only_targeting", "Only when targeting", false};
    setting::Boolean water_check_{*this, "water_check", "Water check", false};
};

}
