#include "modules/combat/triggerbot/Triggerbot.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

Triggerbot::Triggerbot() : Base("combat.triggerbot", "Triggerbot", Category::combat) {
    describe("Attacks automatically when your crosshair is on a target");
    ignore_activation_click_.depends_on(require_mouse_down_);
    allowed_items_.depends_on(limit_to_items_);
    limit_to_items_.describe("Trigger functions only while holding selected items");
    allowed_items_.describe("Items allowed to attack\nAdd items or categories: swords, axes, pickaxes, shovels, hoes, "
                            "blocks, food, potions, hand, slot1-9");
    require_mouse_down_.describe("Only attacks while you hold the attack button");
    extra_delay_.describe(
        "Extra delay after attack cooldown(in ticks)\nNegative values will attack before cooldown is complete");
    mouse_over_delay_.describe("Delay after your crosshair reaches a target before attacking");
    randomization_.describe("Samples each delay from its range. When off, uses the midpoint.");
    ignore_activation_click_.describe(
        "Ignores first manual click\n(unless already hovering a valid target with attack ready)");
    air_crits_.describe("Won't attack in air unless you will crit");
    select_first_hit_.describe("Waits for the opponent to hit you first before attacking");
    target_miss_chance_.describe("Chance to attack without hovering a valid target when attack is ready");
    early_hit_chance_.describe("Chance to attack earlier than attack is ready");
}

const Registration<Triggerbot> registration;

}
