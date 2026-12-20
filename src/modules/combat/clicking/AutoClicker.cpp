#include "modules/combat/clicking/AutoClicker.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

AutoClicker::AutoClicker() : Base("combat.autoclicker", "AutoClicker", Category::combat) {
    describe("Automatically clicks for you while holding the attack button");
    break_blocks_delay_.depends_on(break_blocks_);
    break_blocks_whitelist_.depends_on(break_blocks_);
    break_blocks_whitelist_.set_compact_list(break_blocks_items_);
    limit_items_.set_compact_list(item_whitelist_);
    break_blocks_whitelist_.describe("Only breaks blocks while holding one of the listed items");
    break_blocks_items_.describe("Items that can break blocks\nAdd items or categories: swords, axes, pickaxes, "
                                 "shovels, hoes, blocks, food, potions, hand, slot1-9");
    limit_items_.describe("Only clicks while holding one of the listed items");
    item_whitelist_.describe("Items allowed to click\nAdd items or categories: swords, axes, pickaxes, shovels, hoes, "
                             "blocks, food, potions, hand, slot1-9");
    hold_to_click_.describe("Only clicks while you hold the attack button");
    trigger_mode_.describe("Only clicks while hovering an entity");
    break_blocks_.describe("Stops clicking and holds the attack button while you are aiming at a block");
    break_blocks_delay_.describe("How long you hold the attack button on a block before it starts mining");
    cps_.describe("How many clicks are sent each second");
    randomization_.describe("Normal: plain delay from the CPS range\nExtra: bursts and slow phases\nExtra+: human-like "
                            "timing with drift and fatigue");
    jitter_.describe("Shakes your aim a little on every click");
}

std::string AutoClicker::detailed_suffix() const {
    return cps_.display() + "cps";
}

const Registration<AutoClicker> registration;

}
