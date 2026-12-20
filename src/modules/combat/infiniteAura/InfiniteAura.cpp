#include "modules/combat/infiniteAura/InfiniteAura.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

InfiniteAura::InfiniteAura()
    : Base("combat.infiniteaura", "InfiniteAura", Category::combat) {
    describe("Teleports to distant targets, attacks, then returns");
    cps_.describe("How many times per second it attacks");
    reach_.describe("How far away a target can be to get attacked");
    aim_.describe("Looks at the target from where the hit is made");
    silent_aim_.describe("Only the server sees the look, your camera stays put");
    limit_to_items_.describe("InfiniteAura functions only while holding selected items");
    allowed_items_.describe("Items allowed to use InfiniteAura with\nAdd items or categories: swords, axes, pickaxes, "
                            "shovels, hoes, blocks, food, potions, hand, slot1-9");
    silent_aim_.depends_on(aim_);
    allowed_items_.depends_on(limit_to_items_);
    limit_to_items_.set_compact_list(allowed_items_);
}

const Registration<InfiniteAura> registration;

}
