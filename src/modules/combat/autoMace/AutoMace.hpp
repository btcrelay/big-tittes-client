#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::combat {

class AutoMace final : public Base {
public:
    AutoMace();

    [[nodiscard]] std::string simple_suffix() const override;

    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }
    [[nodiscard]] bool aim() const {
        return aim_.value();
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }
    [[nodiscard]] double aim_range() const {
        return aim_range_.value();
    }
    [[nodiscard]] bool attack() const {
        return attack_.value();
    }
    [[nodiscard]] bool crosshair_check() const {
        return hit_check_.index() == 1;
    }
    [[nodiscard]] double extra_delay_ticks() const {
        return extra_delay_.random();
    }
    [[nodiscard]] bool auto_unequip_elytra() const {
        return auto_unequip_elytra_.value();
    }
    [[nodiscard]] bool re_equip_elytra() const {
        return re_equip_elytra_.value();
    }
    [[nodiscard]] bool smash_only() const {
        return smash_only_.value();
    }
    [[nodiscard]] bool automatic_selection() const {
        return mace_selection_.index() == 1;
    }
    [[nodiscard]] bool density_type() const {
        return mace_type_.index() == 0;
    }
    [[nodiscard]] bool breach_type() const {
        return mace_type_.index() == 1;
    }
    [[nodiscard]] bool stun_slam() const {
        return stun_slam_.value() && shield_method_.index() == 0;
    }
    [[nodiscard]] bool shield_drain() const { return stun_slam_.value() && shield_method_.index() == 1; }
    [[nodiscard]] bool notifications() const { return notifications_.value(); }
    [[nodiscard]] double stun_slam_chance() const {
        return stun_slam_chance_.value();
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    TargetFilter target_filter_{*this};
    setting::Boolean aim_{*this, "aim", "Aim", false};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", false};
    setting::Number aim_range_{*this, "aim_range", "Aim range", 6.0, 2.0, 10.0, 0.1};
    setting::Boolean attack_{*this, "attack", "Attack", false};
    setting::Mode hit_check_{*this, "hit_check", "Hit check", {"Reach", "Crosshair"}};
    setting::Range extra_delay_{*this, "extra_delay", "Extra delay", 0.0, 0.0, -20.0, 20.0, 0.1};
    setting::Boolean auto_unequip_elytra_{*this, "auto_unequip_elytra", "Auto unequip Elytra", false};
    setting::Boolean re_equip_elytra_{*this, "re_equip_elytra", "Re-equip Elytra", false};
    setting::Boolean smash_only_{*this, "smash_only", "Smash only", true};
    setting::Mode mace_selection_{*this, "mace_selection", "Mace selection", {"Manual", "Auto"}};
    setting::Mode mace_type_{*this, "mace_type", "Mace type", {"Density", "Breach"}};
    setting::Boolean stun_slam_{*this, "stun_slam", "Counter shields", false};
    setting::Mode shield_method_{*this, "shield_method", "Method", {"Stun slam", "Shield drain"}};
    setting::Boolean notifications_{*this, "notifications", "Notifications", false};
    setting::Number stun_slam_chance_{*this, "stun_slam_chance", "Chance", 100.0, 0.0, 100.0, 1.0, "%"};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {"swords"}};
};

}
