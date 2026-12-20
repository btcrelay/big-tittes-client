#include "modules/combat/killaura/Killaura.hpp"

#include "modules/Manager.hpp"
#include "rendering/world/View.hpp"

#include <imgui.h>

#include <utility>

namespace bigtittes::client::feature::impl::combat {

Killaura::Killaura() : Base("combat.killaura", "Killaura", Category::combat) {
    describe("Attack targets around you\nwithout aiming at them.");
    allowed_items_.depends_on(limit_to_items_);
    target_color_.depends_on(show_target_);
    attack_color_.depends_on(show_target_);
    attacks_per_second_.describe("How many times per second Killaura attacks");
    swing_range_.describe("Swings at targets inside this range, never lower than the attack range");
    attack_range_.describe("Hits targets inside this range");
    max_angle_.describe("Maximum angle from your view a target can be at");
    max_targets_.describe("How many targets are attacked at once");
    target_mode_.describe(
        "How Killaura should prioritize targets.\nArmor/Threat will default to Distance for non player targets.");
    disable_on_death_.describe("Turns Killaura off when you die");
    require_mouse_down_.describe("Only attacks while the attack button is held");
    gui_check_.describe("Does not attack when inside of a GUI.");
    show_target_.describe("Draws a box around Killaura's targets");
    target_color_.describe("Box color for targets outside of the attack range");
    attack_color_.describe("Box color for targets being attacked");
    limit_to_items_.describe("Killaura functions only while holding selected items");
    allowed_items_.describe("Items allowed to attack with\nAdd items or categories: swords, axes, pickaxes, shovels, "
                            "hoes, blocks, food, potions, hand, slot1-9");
}

void Killaura::publish(std::vector<Shown> shown) {
    std::lock_guard lock(shown_mutex_);
    shown_ = std::move(shown);
}

void Killaura::render() {
    if (!is_enabled() || !show_target_.value() || !rendering::world::ready()) {
        return;
    }
    const auto to_u32 = [](const setting::Color::Value& value) {
        return ImGui::ColorConvertFloat4ToU32({value[0], value[1], value[2], value[3]});
    };
    const ImU32 target = to_u32(target_color_.value());
    const ImU32 attack = to_u32(attack_color_.value());
    const float behind = 1.0F - rendering::world::partial_tick();
    ImDrawList* draw = ImGui::GetBackgroundDrawList();
    std::lock_guard lock(shown_mutex_);
    for (const Shown& box : shown_) {
        float shift[3]{};
        if (!rendering::world::render_offset(box.identifier, box.position, shift)) {
            for (int axis = 0; axis < 3; ++axis) {
                shift[axis] = -box.delta[axis] * behind;
            }
        }
        float low[3]{};
        float high[3]{};
        for (int axis = 0; axis < 3; ++axis) {
            low[axis] = box.low[axis] + shift[axis];
            high[axis] = box.high[axis] + shift[axis];
        }
        rendering::world::box_filled(draw, low, high, box.attacking ? attack : target);
    }
}

const Registration<Killaura> registration;

}
