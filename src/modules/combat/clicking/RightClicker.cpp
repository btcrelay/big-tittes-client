#include "modules/combat/clicking/RightClicker.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

RightClicker::RightClicker() : Base("combat.rightclicker", "RightClicker", Category::combat) {
    describe("Automatically right clicks for you while holding the use button");
    cps_.describe("How many right clicks are sent each second");
    start_delay_.describe("How long you hold right click before it starts clicking");
    randomization_.describe("Normal: plain delay from the CPS range\nExtra: bursts and slow phases\nExtra+: human-like "
                            "timing with drift and fatigue");
    jitter_.describe("Shakes your aim a little on every click");
    item_whitelist_.depends_on(use_item_whitelist_);
    use_item_whitelist_.describe("Only right clicks while holding one of the listed items");
    item_whitelist_.describe("Items allowed to right click\nAdd items or categories: swords, axes, pickaxes, shovels, "
                             "hoes, blocks, food, potions, hand, slot1-9");
}

std::string RightClicker::detailed_suffix() const {
    return cps_.display() + "cps";
}

const Registration<RightClicker> registration;

}
