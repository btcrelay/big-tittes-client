#include "modules/player/knockbackDelay/KnockbackDelay.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

KnockbackDelay::KnockbackDelay() : Base("player.knockbackdelay", "KnockbackDelay", Category::player) {
    describe("Delays incoming knockback packets");
    chance_.describe("Chance of delaying knockback");
    air_delay_.describe("How long knockback is held right after you left the ground (ms)");
    ground_delay_.describe("How long knockback is held while you've been on the ground (ms)");
    water_check_.describe("Won't delay knockback if in water");
}

std::string KnockbackDelay::detailed_suffix() const {
    return holding_.load() ? "\xC2\xA7"
                             "cHolding"
                           : ground_delay_.display() + "ms";
}

const Registration<KnockbackDelay> registration;

}
