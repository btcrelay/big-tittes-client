#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Number.hpp"

#include <string>

namespace bigtittes::client::feature::impl::player {

class HitSwap final : public Base {
public:
    HitSwap();

    [[nodiscard]] bool maces() const {
        return maces_.value();
    }
    [[nodiscard]] bool smash_only() const {
        return maces_.value() && smash_only_.value();
    }
    [[nodiscard]] bool breach_maces() const {
        return maces_.value() && breach_maces_.value();
    }
    [[nodiscard]] bool density_maces() const {
        return maces_.value() && density_maces_.value();
    }
    [[nodiscard]] bool stun_slam() const {
        return maces_.value() && stun_slam_.value();
    }
    [[nodiscard]] bool axes() const {
        return axes_.value();
    }
    [[nodiscard]] bool swords() const {
        return swords_.value();
    }
    [[nodiscard]] bool spears() const { return spears_.value(); }
    [[nodiscard]] double spear_distance() const { return spear_distance_.value(); }
    [[nodiscard]] double spear_chance() const { return spear_chance_.value(); }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    setting::Boolean maces_{*this, "maces", "Maces", true};
    setting::Boolean smash_only_{*this, "smash_only", "Smash only", true};
    setting::Boolean breach_maces_{*this, "breach_maces", "Breach maces", false};
    setting::Boolean density_maces_{*this, "density_maces", "Density maces", true};
    setting::Boolean stun_slam_{*this, "stun_slam", "Stun slam", false};
    setting::Boolean axes_{*this, "axes", "Axes", true};
    setting::Boolean swords_{*this, "swords", "Swords", false};
    setting::Boolean spears_{*this, "spears", "Spears", false};
    setting::Number spear_distance_{*this, "spear_distance", "Distance", 4.0, 0.0, 6.0, 0.1, " m"};
    setting::Number spear_chance_{*this, "spear_chance", "Chance", 100.0, 0.0, 100.0, 1.0, "%"};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {"swords"}};
};

}
