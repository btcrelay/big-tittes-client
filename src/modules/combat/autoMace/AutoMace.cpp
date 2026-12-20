#include "modules/combat/autoMace/AutoMace.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

AutoMace::AutoMace() : Base("combat.automace", "AutoMace", Category::combat) {
    describe("Swaps to your mace for smash attacks, and can aim, attack and drop your Elytra to land them");
    aim_.describe("Aims at the nearest valid target while falling for a smash attack");
    silent_aim_.describe("Uses Silent Aim system");
    aim_range_.describe("Maximum horizontal distance to search for targets");
    attack_.describe("Automatically attacks valid mace targets");
    hit_check_.describe("Reach - Hits whoever's hitbox is in reach, like the server allows\nCrosshair - Only hits what "
                        "your look is exactly on");
    extra_delay_.describe(
        "Extra delay after attack cooldown(in ticks)\nNegative values will attack before cooldown is complete");
    auto_unequip_elytra_.describe("Equips a hotbar chestplate when your predicted fall can reach a mace target");
    re_equip_elytra_.describe("Puts the Elytra back on after upward mace bounce movement is detected");
    smash_only_.describe("Only swap to mace if will smash");
    mace_selection_.describe(
        "Manual uses Mace type. Auto chooses the best mace enchantment for your fall distance and target armor.");
    mace_type_.describe("Selects which mace enchantment AutoMace should use. Bind this setting to cycle it in game.");
    stun_slam_.describe("Choose how to handle a target actively blocking with a shield");
    shield_method_.describe("Stun slam opens with an axe. Shield drain hits the shield with the mace.");
    stun_slam_chance_.describe("Chance to use the selected shield counter");
    notifications_.describe("Shows when a shield counter or mace swap starts");
    limit_to_items_.describe("AutoMace functions only while holding selected items");
    allowed_items_.describe("Items allowed to use AutoMace with\nAdd items or categories: swords, axes, pickaxes, "
                            "shovels, hoes, blocks, food, potions, hand, slot1-9");
    silent_aim_.depends_on(aim_);
    aim_range_.depends_on(aim_);
    extra_delay_.depends_on(attack_);
    hit_check_.depends_on(attack_);
    re_equip_elytra_.depends_on(auto_unequip_elytra_);
    mace_type_.depends_on(mace_selection_, {0});
    shield_method_.depends_on(stun_slam_);
    stun_slam_chance_.depends_on(stun_slam_);
    allowed_items_.depends_on(limit_to_items_);
    limit_to_items_.set_compact_list(allowed_items_);
}

std::string AutoMace::simple_suffix() const {
    return std::string(automatic_selection() ? mace_selection_.value() : mace_type_.value());
}

const Registration<AutoMace> registration;

}
