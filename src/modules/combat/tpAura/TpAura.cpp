#include "modules/combat/tpAura/TpAura.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

TpAura::TpAura() : Base("combat.tpaura", "TPAura", Category::combat) {
    describe("Orbits the nearest target and attacks it");
    distance_.describe("How far away a target can be to get selected");
    cps_.describe("How many times per second it attacks");
    height_.describe("Raises the orbit by a tenth of a block per step");
    limit_to_items_.describe("TPAura functions only while holding selected items");
    allowed_items_.describe("Items allowed to use TPAura with\nAdd items or categories: swords, axes, pickaxes, "
                            "shovels, hoes, blocks, food, potions, hand, slot1-9");
    allowed_items_.depends_on(limit_to_items_);
    limit_to_items_.set_compact_list(allowed_items_);
}

const Registration<TpAura> registration;

}
