#pragma once

#include "modules/Base.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <string>

namespace bigtittes::client::feature::impl::misc {

class AutoAnchor final : public Base {
public:
    AutoAnchor();

    [[nodiscard]] bool on_place() const {
        return mode_.index() == 1;
    }
    [[nodiscard]] bool safe_anchor() const {
        return safe_anchor_.value();
    }
    [[nodiscard]] bool only_own() const { return safe_anchor() && only_own_.value(); }
    [[nodiscard]] bool detonate() const { return detonate_.value(); }
    [[nodiscard]] double damage_limit() const { return damage_limit_.value(); }
    [[nodiscard]] double protect_at() const { return protect_at_.value(); }
    [[nodiscard]] double reduction_target() const { return reduction_target_.value(); }
    [[nodiscard]] std::string safe_blocks() const { return safe_blocks_.enabled_names(); }
    [[nodiscard]] int maximum_blocks() const { return static_cast<int>(maximum_blocks_.value()); }
    [[nodiscard]] double safe_placement_delay() const { return safe_placement_delay_.value(); }
    [[nodiscard]] bool explosion_item_whitelist() const {
        return explosion_item_whitelist_.value();
    }
    [[nodiscard]] std::string explosion_items() const {
        return explosion_item_.enabled_names();
    }
    [[nodiscard]] bool aim_assist() const {
        return aim_assist_.value();
    }
    [[nodiscard]] bool silent_aim() const {
        return silent_aim_.value();
    }
    [[nodiscard]] float aim_speed() const {
        return static_cast<float>(aim_speed_.value());
    }
    [[nodiscard]] double delay() const {
        return delay_.random();
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"On bind", "On place"}};
    setting::Boolean detonate_{*this, "detonate", "Detonate", true};
    setting::Boolean safe_anchor_{*this, "safe_anchor", "Safe anchor", false};
    setting::Boolean only_own_{*this, "only_own_anchors", "Only own anchors", false};
    setting::Number damage_limit_{*this, "damage_limit", "Damage limit", 12.0, 0.0, 85.0, 0.5, " HP"};
    setting::Number protect_at_{*this, "protect_at_damage", "Protect at damage", 6.0, 0.0, 85.0, 0.5, " HP"};
    setting::Number reduction_target_{*this, "reduction_target", "Reduction target", 4.0, 0.0, 85.0, 0.5, " HP"};
    setting::List safe_blocks_{*this, "safe_block_whitelist", "Safe block whitelist", {"obsidian", "cobblestone", "glowstone"}};
    setting::Number maximum_blocks_{*this, "maximum_blocks", "Maximum blocks", 2.0, 0.0, 8.0, 1.0};
    setting::Number safe_placement_delay_{*this, "safe_placement_delay", "Safe placement delay", 50.0, 0.0, 500.0, 1.0, " ms"};
    setting::Boolean explosion_item_whitelist_{*this, "explosion_item_whitelist", "Explosion item whitelist", false};
    setting::List explosion_item_{*this, "explosion_item", "Explosion item", {"totem_of_undying"}};
    setting::Boolean aim_assist_{*this, "aim_assist", "Aim assist", true};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", true};
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 12.0, 1.0, 15.0, 0.1};
    setting::Range delay_{*this, "delay", "Delay", 25.0, 50.0, 0.0, 500.0, 1.0};
};

}
