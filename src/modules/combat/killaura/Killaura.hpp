#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/List.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <algorithm>
#include <cstdint>
#include <mutex>
#include <string>
#include <vector>

namespace bigtittes::client::feature::impl::combat {

class Killaura final : public Base {
public:
    enum class TargetMode { distance, yaw, armor, threat, health };

    // a target box in world space for Show target, written on the game thread every tick
    struct Shown {
        std::uint32_t identifier = 0;
        float position[3]{};
        float low[3]{};
        float high[3]{};
        // tick movement, so the box can be drawn between ticks
        float delta[3]{};
        bool attacking = false;
    };

    Killaura();

    void render() override;
    void publish(std::vector<Shown> shown);

    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }
    [[nodiscard]] double attacks_per_second() const {
        return attacks_per_second_.random();
    }
    [[nodiscard]] double attack_range() const {
        return attack_range_.value();
    }
    [[nodiscard]] double swing_range() const {
        return std::max(swing_range_.value(), attack_range_.value());
    }
    [[nodiscard]] double max_angle() const {
        return max_angle_.value();
    }
    [[nodiscard]] int max_targets() const {
        return static_cast<int>(max_targets_.value());
    }
    [[nodiscard]] TargetMode target_mode() const {
        return static_cast<TargetMode>(target_mode_.index());
    }
    [[nodiscard]] bool disable_on_death() const {
        return disable_on_death_.value();
    }
    [[nodiscard]] bool require_mouse_down() const {
        return require_mouse_down_.value();
    }
    [[nodiscard]] bool gui_check() const {
        return gui_check_.value();
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }

private:
    TargetFilter target_filter_{*this};
    setting::Range attacks_per_second_{*this, "attacks_per_second", "Attacks per Second", 6.0, 13.0, 1.0, 20.0, 0.1};
    setting::Number swing_range_{*this, "swing_range", "Swing range", 4.0, 0.0, 6.0, 0.1};
    setting::Number attack_range_{*this, "attack_range", "Attack range", 3.5, 0.0, 6.0, 0.1};
    setting::Number max_angle_{*this, "max_angle", "Max angle", 90.0, 1.0, 360.0, 5.0};
    setting::Number max_targets_{*this, "max_targets", "Max targets", 1.0, 1.0, 6.0, 1.0};
    setting::Mode target_mode_{*this, "target_mode", "Target Mode", {"Distance", "Yaw", "Armor", "Threat", "Health"}};
    setting::Boolean disable_on_death_{*this, "disable_on_death", "Disable on death", false};
    setting::Boolean require_mouse_down_{*this, "require_mouse_down", "Require mouse down", false};
    setting::Boolean gui_check_{*this, "gui_check", "GUI check", true};
    setting::Boolean show_target_{*this, "show_target", "Show target", false};
    setting::Color target_color_{
        *this, "target_color", "Target Color", {255.0F / 255.0F, 200.0F / 255.0F, 112.0F / 255.0F, 50.0F / 255.0F}};
    setting::Color attack_color_{*this, "attack_color", "Attack Color", {1.0F, 0.0F, 0.0F, 100.0F / 255.0F}};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {}};

    std::mutex shown_mutex_;
    std::vector<Shown> shown_;
};

}
