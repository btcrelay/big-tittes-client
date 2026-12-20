#include "modules/combat/jumpReset/JumpReset.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

JumpReset::JumpReset() : Base("combat.jumpreset", "JumpReset", Category::combat) {
    describe("Reduces knockback taken by jumping when hit");
    chance_.describe("Chance of reducing knockback");
    accuracy_.describe("If you will jump, this is the chance that you will actually land a perfect jump reset on time");
    only_when_targeting_.describe("Only reduce knockback while being face to face with opponent");
    water_check_.describe("Won't reduce knockback if in water");
}

std::string JumpReset::detailed_suffix() const {
    return chance_.display() + "%";
}

const Registration<JumpReset> registration;

}
