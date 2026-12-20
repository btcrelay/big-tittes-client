#pragma once

#include "modules/Base.hpp"
#include "modules/TargetFilter.hpp"
#include "modules/setting/Boolean.hpp"
#include "modules/setting/Color.hpp"
#include "modules/setting/Mode.hpp"
#include "modules/setting/Number.hpp"
#include "modules/setting/Range.hpp"

#include <imgui.h>

#include <array>
#include <mutex>
#include <optional>
#include <string>

namespace bigtittes::client::feature::impl::combat {

class CrystalAura final : public Base {
public:
    enum class TargetMode { distance, yaw, armor, health };
    enum class Optimization { rapid_fire, predict, none };

    // what the hook hands over for drawing; positions are world blocks/feet
    struct Shown {
        // auto: the action block in its action's colour; manual: the hovered base in its safety colour
        std::optional<std::array<int, 3>> block;
        ImU32 block_color = 0;
        bool has_target = false;
        std::uint32_t target_identifier = 0;
        float target_feet[3]{};
        float target_radius = 0.7F;
        float target_height = 1.8F;
        bool attacking = false;
        // center screen: crystals in the hotbar, whether an action runs, the status tag
        int crystal_count = 0;
        bool acting = false;
        std::string status;
        bool show_status = false;
    };

    CrystalAura();

    [[nodiscard]] std::string detailed_suffix() const override;
    void render() override;

    [[nodiscard]] bool manual() const {
        return mode_.index() == 1;
    }

    // auto
    [[nodiscard]] const TargetFilter& target_filter() const {
        return target_filter_;
    }
    [[nodiscard]] TargetMode target_mode() const {
        return static_cast<TargetMode>(target_mode_.index());
    }
    [[nodiscard]] double range() const {
        return range_.value();
    }
    [[nodiscard]] double max_angle() const {
        return max_angle_.value();
    }
    [[nodiscard]] float aim_speed() const {
        return static_cast<float>(manual() ? manual_aim_speed_.value() : aim_speed_.value());
    }
    [[nodiscard]] bool aims() const { return aim_.value(); }
    [[nodiscard]] double aim_accuracy() const { return aim_accuracy_.value() / 100.0; }
    [[nodiscard]] bool silent_aim() const {
        return manual() ? manual_silent_aim_.value() : silent_aim_.value();
    }
    [[nodiscard]] double min_efficiency() const {
        return min_efficiency_.value();
    }
    [[nodiscard]] double delay() const {
        return manual() ? manual_delay_.random() : delay_.random();
    }
    [[nodiscard]] double max_self_damage() const {
        return manual() ? manual_max_self_damage_.value() : max_self_damage_.value();
    }
    [[nodiscard]] bool blatant() const {
        return !manual() && blatant_.value();
    }
    [[nodiscard]] bool auto_obsidian() const {
        return auto_obsidian_.value();
    }
    [[nodiscard]] bool anti_suicide() const {
        return manual() ? manual_anti_suicide_.value() : anti_suicide_.value();
    }
    [[nodiscard]] Optimization optimization() const {
        return static_cast<Optimization>(manual() ? manual_optimization_.index() : optimization_.index());
    }
    [[nodiscard]] double rapid_min_efficiency() const {
        return rapid_min_efficiency_.value();
    }
    [[nodiscard]] bool predict_attack_velocity() const {
        return predict_attack_velocity_.value();
    }
    [[nodiscard]] bool center_screen() const {
        return center_screen_.value();
    }
    [[nodiscard]] bool show_target() const {
        return show_target_.value();
    }

    // manual
    [[nodiscard]] bool place_obsidian() const {
        return place_obsidian_.value();
    }
    [[nodiscard]] bool show_target_block() const {
        return show_target_block_.value();
    }

    void publish(Shown shown, std::string suffix);

protected:
    void on_disable() override;

private:
    void render_center(ImDrawList* draw, const Shown& shown) const;

    setting::Mode mode_{*this, "mode", "Mode", {"Auto", "Manual"}};

    TargetFilter target_filter_{*this};
    setting::Boolean aim_{*this, "aim", "Aim", true};
    setting::Number aim_accuracy_{*this, "aim_accuracy", "Aim accuracy", 100.0, 0.0, 100.0, 1.0, "%"};
    setting::Mode target_mode_{*this, "target_mode", "Target Mode", {"Distance", "Yaw", "Armor", "Health"}};
    setting::Number range_{*this, "range", "Range", 4.5, 0.0, 6.0, 0.1, "m"};
    setting::Number max_angle_{*this, "max_angle", "Max angle", 120.0, 1.0, 360.0, 5.0};
    setting::Number aim_speed_{*this, "aim_speed", "Aim speed", 4.5, 1.0, 10.0, 0.1};
    setting::Boolean silent_aim_{*this, "silent_aim", "Silent aim", false};
    setting::Number min_efficiency_{*this, "min_efficiency", "Min efficiency", 50.0, 0.0, 100.0, 1.0, "%"};
    setting::Range delay_{*this, "delay", "Delay", 25.0, 75.0, 0.0, 500.0, 1.0};
    setting::Number max_self_damage_{*this, "max_self_damage", "Max self damage", 19.0, 0.0, 20.0, 1.0, "HP"};
    setting::Boolean blatant_{*this, "blatant", "Blatant", false};
    setting::Boolean auto_obsidian_{*this, "auto_obsidian", "Auto obsidian", false};
    setting::Boolean anti_suicide_{*this, "anti_suicide", "Anti suicide", true};
    setting::Mode optimization_{*this, "optimization", "Optimization", {"Rapid fire", "Predict", "None"}, 2};
    setting::Number rapid_min_efficiency_{*this, "rapid_min_efficiency", "Rapid min efficiency", 50.0, 0.0, 100.0, 1.0, "%"};
    setting::Boolean predict_attack_velocity_{*this, "predict_attack_velocity", "Predict attack velocity", true};
    setting::Boolean center_screen_{*this, "center_screen", "Center screen", true};
    setting::Boolean show_target_{*this, "show_target", "Show target", false};
    setting::Color target_color_{*this, "target_color", "Target color", {1.0F, 40.0F / 255.0F, 1.0F, 50.0F / 255.0F}};
    setting::Color attack_color_{*this, "attack_color", "Attack color", {169.0F / 255.0F, 0.0F, 1.0F, 1.0F}};

    setting::Number manual_aim_speed_{*this, "manual_aim_speed", "Aim speed", 4.5, 1.0, 10.0, 0.1};
    setting::Boolean manual_silent_aim_{*this, "manual_silent_aim", "Silent aim", false};
    setting::Boolean manual_anti_suicide_{*this, "manual_anti_suicide", "Anti suicide", true};
    setting::Number manual_max_self_damage_{*this, "manual_max_self_damage", "Max self damage", 19.0, 0.0, 20.0, 1.0, "HP"};
    setting::Range manual_delay_{*this, "manual_delay", "Delay", 0.0, 50.0, 0.0, 500.0, 1.0};
    setting::Mode manual_optimization_{*this, "manual_optimization", "Optimization", {"Rapid fire", "Predict", "None"}, 2};
    setting::Boolean place_obsidian_{*this, "place_obsidian", "Place obsidian", false};
    setting::Boolean show_target_block_{*this, "show_target_block", "Show target block", true};

    mutable std::mutex mutex_;
    Shown shown_;
    std::string suffix_;
};

}
