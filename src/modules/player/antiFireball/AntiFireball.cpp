#include "modules/player/antiFireball/AntiFireball.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

AntiFireball::AntiFireball() : Base("player.antifireball", "AntiFireball", Category::player) {
    describe(
        "Aims and swings at a fireball to reflect it.\nBy default will only attack fireballs heading towards you.");
    move_on_finish_.depends_on(stop_movement_);
    angle_limit_.describe("How far off your view a fireball can be and still get picked");
    aim_speed_.describe("How fast you turn onto the fireball");
    stop_movement_.describe("Forces you to stand when attacking fireball");
    move_on_finish_.describe("Will repress your movement keys after attacking");
    silent_aim_.describe("Uses Silent Aim system");
}

const Registration<AntiFireball> registration;

}
