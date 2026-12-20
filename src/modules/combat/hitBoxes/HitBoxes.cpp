#include "modules/combat/hitBoxes/HitBoxes.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

HitBoxes::HitBoxes() : Base("combat.hitboxes", "HitBoxes", Category::combat) {
    describe("Expands entities hitboxes");
    expand_amount_.describe("How far every side of an entity's hitbox is pushed out");
}

float HitBoxes::expansion() const {
    return is_enabled() ? static_cast<float>(expand_amount_.value()) : 0.0F;
}

const Registration<HitBoxes> registration;

}
