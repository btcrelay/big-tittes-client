#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <cstdint>
#include <mutex>
#include <string>

namespace bigtittes::client::feature::impl::combat {

class SilentAura final : public Base {
public:
    enum class TargetMode { distance, yaw, armor, threat, health };

    // the target as the game thread last saw it, for Show target
    struct Shown {
        bool valid = false;
        std::uint32_t identifier = 0;
        float position[3]{};
        float delta[3]{};
        float low[3]{};
        float high[3]{};
        // players get a fixed 0.7, everything else its width, like the reference
        float ring_radius = 0.7F;
        bool looking = false;
    };

    SilentAura();

    void render() override;
    void publish(const Shown& shown);

    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }
    [[nodiscard]] double aim_speed() const {
        return aim_speed_.value();
    }
    [[nodiscard]] int minimum_cps() const {
        return static_cast<int>(attacks_per_second_.low());
    }
    [[nodiscard]] int maximum_cps() const {
        return static_cast<int>(attacks_per_second_.high());
    }
    [[nodiscard]] double extra_swing_distance() const {
        return extra_swing_distance_.value();
    }
    [[nodiscard]] double max_angle() const {
        return max_angle_.value();
    }
    [[nodiscard]] TargetMode target_mode() const {
        return static_cast<TargetMode>(target_mode_.index());
    }
    [[nodiscard]] bool closest_area() const {
        return target_area_.index() == 1;
    }
    [[nodiscard]] bool shield_check() const {
        return shield_check_.value();
    }
    [[nodiscard]] bool switch_targets() const {
        return switch_.value();
    }
    [[nodiscard]] bool disable_on_death() const {
        return disable_on_death_.value();
    }
    [[nodiscard]] bool break_blocks() const {
        return break_blocks_.value();
    }
    [[nodiscard]] double break_blocks_delay() const {
        return break_blocks_delay_.random();
    }
    [[nodiscard]] bool break_blocks_whitelist() const {
        return break_blocks_whitelist_.value();
    }
    [[nodiscard]] std::string block_break_items() const {
        return block_break_items_.enabled_names();
    }
    [[nodiscard]] bool require_mouse_down() const {
        return require_mouse_down_.value();
    }
    [[nodiscard]] bool proper_movement() const {
        return movement_.index() == 1;
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    TargetFilter target_filter_{*this};
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 7.0, 1.0, 10.0, 0.1};
    setting::Range attacks_per_second_{*this, "attacks_per_second", "Attacks per Second", 6.0, 13.0, 1.0, 20.0, 1.0};
    setting::Number extra_swing_distance_{*this, "extra_swing_distance", "Extra swing distance", 1.0, 0.0, 3.0, 0.1};
    setting::Number max_angle_{*this, "max_angle", "Max angle", 120.0, 1.0, 360.0, 5.0};
    setting::Mode target_mode_{*this, "target_mode", "Target mode", {"Distance", "Yaw", "Armor", "Threat", "Health"}};
    setting::Mode target_area_{*this, "target_area", "Target area", {"Center", "Closest"}};
    setting::Boolean shield_check_{*this, "shield_check", "Shield check", false};
    setting::Boolean switch_{*this, "switch", "Switch", false};
    setting::Boolean disable_on_death_{*this, "disable_on_death", "Disable on death", false};
    setting::Boolean break_blocks_{*this, "break_blocks", "Break blocks", false};
    setting::Range break_blocks_delay_{*this, "break_blocks_delay", "Break blocks delay", 0.0, 10.0, 0.0, 2000.0, 1.0};
    setting::Boolean break_blocks_whitelist_{*this, "break_blocks_whitelist", "Break blocks whitelist", false};
    setting::List block_break_items_{*this, "block_break_items", "Block breaking items", {"pickaxes", "shovels"}};
    setting::Boolean require_mouse_down_{*this, "require_mouse_down", "Require mouse down", false};
    setting::Boolean show_target_{*this, "show_target", "Show target", false};
    setting::Color target_color_{
        *this, "target_color", "Target color", {1.0F, 200.0F / 255.0F, 112.0F / 255.0F, 50.0F / 255.0F}};
    setting::Color attack_color_{*this, "attack_color", "Attack color", {1.0F, 0.0F, 0.0F, 100.0F / 255.0F}};
    setting::Mode render_type_{*this, "render_type", "Render type", {"Ring", "Box"}};
    setting::Mode movement_{*this, "movement", "Movement", {"None", "Proper"}, 1};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {}};

    std::mutex shown_mutex_;
    Shown shown_;
};

}
