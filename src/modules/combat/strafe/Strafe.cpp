#include "modules/combat/strafe/Strafe.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::combat {

Strafe::Strafe() : Base("combat.strafe", "Strafe", Category::combat) {
    describe("Pushes you around the AimAssist target while you fight it");
    distance_.describe("How close the target has to be for the push");
    speed_.describe("How hard each push is");
    target_min_angle_.describe("The target has to be inside this view angle of yours");
    self_min_angle_.describe("You have to be inside this view angle of the target");
}

const Registration<Strafe> registration;

}
