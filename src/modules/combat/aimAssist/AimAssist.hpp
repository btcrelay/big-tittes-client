#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/List.hpp"

namespace bigtittes::client::feature::impl::combat {

class AimAssist final : public Base {
public:
    enum class TargetMode { yaw, distance };

    AimAssist();

    [[nodiscard]] std::string detailed_suffix() const override;

    [[nodiscard]] bool adaptive() const;
    [[nodiscard]] bool require_mouse_down() const;
    [[nodiscard]] bool aim_vertically() const;
    [[nodiscard]] double vertical_speed() const;
    [[nodiscard]] double horizontal_speed() const;
    [[nodiscard]] double max_angle() const;
    [[nodiscard]] double distance() const;
    [[nodiscard]] TargetMode target_mode() const;
    [[nodiscard]] bool closest_area() const;
    [[nodiscard]] bool check_block_break() const {
        return check_block_break_.value();
    }
    [[nodiscard]] bool break_blocks_whitelist() const {
        return break_blocks_whitelist_.value();
    }
    [[nodiscard]] std::string break_blocks_items() const {
        return break_blocks_items_.enabled_names();
    }
    [[nodiscard]] bool limit_to_items() const {
        return limit_to_items_.value();
    }
    [[nodiscard]] std::string allowed_items() const {
        return allowed_items_.enabled_names();
    }
    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }

private:
    setting::Mode mode_{*this, "mode", "Mode", {"Simple", "Adaptive"}};
    TargetFilter target_filter_{*this};
    setting::Boolean require_mouse_down_{*this, "require_mouse_down", "Require mouse down", true};
    setting::Boolean check_block_break_{*this, "check_block_break", "Check block break", false};
    setting::Boolean break_blocks_whitelist_{*this, "break_blocks_whitelist", "Break blocks whitelist", false};
    setting::List break_blocks_items_{*this, "break_blocks_items", "Items", {"pickaxes", "shovels"}};
    setting::Boolean aim_vertically_{*this, "aim_vertically", "Aim vertically", false};
    setting::Number vertical_speed_{*this, "vertical_speed", "Vertical speed", 5.0, 1.0, 10.0, 0.1};
    setting::Number horizontal_speed_{*this, "horizontal_speed", "Horizontal speed", 5.0, 1.0, 10.0, 0.1};
    setting::Number max_angle_{*this, "max_angle", "Max angle", 180.0, 1.0, 360.0, 1.0};
    setting::Number distance_{*this, "distance", "Distance", 5.0, 1.0, 8.0, 0.1};
    setting::Boolean limit_to_items_{*this, "limit_to_items", "Limit to items", false};
    setting::List allowed_items_{*this, "allowed_items", "Allowed Items", {"swords"}};
    setting::Mode target_area_{*this, "target_area", "Target area", {"Closest", "Center"}};
    setting::Mode target_mode_{*this, "target_mode", "Target mode", {"Yaw", "Distance"}};
};

}
