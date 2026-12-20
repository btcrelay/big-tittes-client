#include "modules/misc/autoAnchor/AutoAnchor.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

AutoAnchor::AutoAnchor() : Base("misc.autoanchor", "AutoAnchor", Category::misc) {
    describe("Places, charges, and detonates a respawn anchor");
    mode_.describe("On bind - places, charges, and detonates on keybind press\nOn place - automatically charges and "
                   "detonates after you place an anchor");
    safe_anchor_.describe("Checks estimated self-damage and places cover before detonating.");
    only_own_.describe("Only uses anchors placed during the current sequence.");
    detonate_.describe("Turn off to charge once and finish without detonating.");
    damage_limit_.describe("Cancels detonation above this estimated self-damage.");
    protect_at_.describe("Starts placing cover at or above this estimated self-damage.");
    reduction_target_.describe("Stops adding cover at or below this estimated self-damage.");
    safe_blocks_.describe("Hotbar blocks allowed for blast cover.");
    only_own_.depends_on(safe_anchor_);
    damage_limit_.depends_on(safe_anchor_);
    protect_at_.depends_on(safe_anchor_);
    reduction_target_.depends_on(safe_anchor_);
    safe_blocks_.depends_on(safe_anchor_);
    maximum_blocks_.depends_on(safe_anchor_);
    safe_placement_delay_.depends_on(safe_anchor_);
    explosion_item_whitelist_.describe(
        "Swaps to the first whitelisted hotbar item before exploding\ninstead of swapping back to the anchor");
    explosion_item_.describe("Items to explode the anchor with\nAdd items or categories: swords, axes, pickaxes, "
                             "shovels, hoes, blocks, food, potions, hand, slot1-9");
    aim_assist_.describe("Holds center of the anchor target");
    silent_aim_.describe("Uses Silent Aim system");
    aim_speed_.describe("Speed of aim when placing/charging anchors");
    delay_.describe("Delay between each action");
    explosion_item_.depends_on(explosion_item_whitelist_);
    explosion_item_whitelist_.set_compact_list(explosion_item_);
    silent_aim_.depends_on(aim_assist_);
    aim_speed_.depends_on(aim_assist_);
}

const Registration<AutoAnchor> registration;

}
