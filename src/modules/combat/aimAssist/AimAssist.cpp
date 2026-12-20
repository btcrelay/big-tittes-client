#include "modules/combat/aimAssist/AimAssist.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

AimAssist::AimAssist() : Base("combat.aimassist", "AimAssist", Category::combat) {
    describe("Smoothly aims to closest valid target");
    vertical_speed_.depends_on(aim_vertically_);
    break_blocks_whitelist_.depends_on(check_block_break_);
    break_blocks_whitelist_.set_compact_list(break_blocks_items_);
    limit_to_items_.set_compact_list(allowed_items_);
    check_block_break_.describe("Prevents from aiming while breaking blocks");
    break_blocks_whitelist_.describe("Only counts as breaking blocks while holding one of the listed items");
    break_blocks_items_.describe("Items used to break blocks\nAdd items or categories: swords, axes, pickaxes, "
                                 "shovels, hoes, blocks, food, potions, hand, slot1-9");
    limit_to_items_.describe("AimAssist functions only while holding selected items");
    allowed_items_.describe("Items allowed to aim\nAdd items or categories: swords, axes, pickaxes, shovels, hoes, "
                            "blocks, food, potions, hand, slot1-9");
    vertical_speed_.describe("How fast you are pulled up and down towards the target");
    horizontal_speed_.describe("How fast you are pulled left and right towards the target");
    mode_.describe("Simple - Lightweight smooth aiming\nAdaptive - Advanced tracking with adaptive behavior");
    require_mouse_down_.describe("Only aim while mouse is down");
    aim_vertically_.describe("Aims up and down as well");
    max_angle_.describe("Maximum allowed angle to still aim at target");
    distance_.describe("Maximum distance allowed to still aim at target");
    target_mode_.describe(
        "How Aimassist should prioritize targets\nArmor/Threat will default to Distance for non player targets");
    target_area_.describe(
        "Where Aimassist will aim towards\nCenter: Center of entity\nClosest: Closest position on entity hitbox");
}

bool AimAssist::adaptive() const {
    return mode_.index() == 1;
}
bool AimAssist::require_mouse_down() const {
    return require_mouse_down_.value();
}
bool AimAssist::aim_vertically() const {
    return aim_vertically_.value();
}
double AimAssist::vertical_speed() const {
    return vertical_speed_.value();
}
double AimAssist::horizontal_speed() const {
    return horizontal_speed_.value();
}
double AimAssist::max_angle() const {
    return max_angle_.value();
}
double AimAssist::distance() const {
    return distance_.value();
}

bool AimAssist::closest_area() const {
    return target_area_.index() == 0;
}

AimAssist::TargetMode AimAssist::target_mode() const {
    return target_mode_.index() == 1 ? TargetMode::distance : TargetMode::yaw;
}

std::string AimAssist::detailed_suffix() const {
    return horizontal_speed_.display();
}

const Registration<AimAssist> registration;

}
