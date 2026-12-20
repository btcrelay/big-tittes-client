#include "modules/misc/autoPearl/AutoPearl.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

AutoPearl::AutoPearl() : Base("misc.autopearl", "AutoPearl", Category::misc) {
    describe("Aims and throws a pearl at an enemies pearl trajectory.");
    mode_.describe("On bind - searches for thrown pearls and throws upon pressing bind\nAggro - Throws pearl as soon "
                   "as enemy throws theirs");
    aim_speed_.describe("How quickly your aim moves towards the pearl");
    angle_limit_.describe("Maximum angle from your crosshair a pearl can be\nin order to be chased");
    min_health_.describe("Minimum amount of health you must have\nin order to throw a pearl");
    distance_limit_.describe("The minimum distance a pearl needs to land away from you\nin order to pearl towards it.");
    vertical_check_.describe(
        "Doesn't attempt to chase pearls that are landing a certain amount above your current Y position.");
    cooldown_.describe("Minimum delay between pearl throws");
    silent_aim_.describe("Uses Silent Aim system");
    limit_to_items_.describe("AutoPearl only functions while holding selected items");
    allowed_items_.describe("Items allowed to use AutoPearl with\nAdd items or categories: swords, axes, pickaxes, "
                            "shovels, hoes, blocks, food, potions, hand, slot1-9");
    allowed_items_.depends_on(limit_to_items_);
    limit_to_items_.set_compact_list(allowed_items_);
}

const Registration<AutoPearl> registration;

}
