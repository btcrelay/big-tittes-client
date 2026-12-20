#include "modules/combat/velocity/Velocity.hpp"

#include "modules/Manager.hpp"
#include "engine/math/Random.hpp"

#include <algorithm>
#include <random>

namespace bigtittes::client::feature::impl::combat {
namespace {

std::mt19937& engine() {
    std::mt19937& generator = bigtittes::engine::logic::random_engine();
    return generator;
}

}

Velocity::Velocity() : Base("combat.velocity", "Velocity", Category::combat) {
    describe("Reduces knockback taken");
    kite_horizontal_.depends_on(kite_mode_);
    kite_vertical_.depends_on(kite_mode_);
    always_kite_.depends_on(kite_mode_);
    horizontal_.describe("How much horizontal knockback you keep");
    vertical_.describe("How much vertical knockback you keep");
    kite_horizontal_.describe("How much horizontal knockback you take while kiting");
    kite_vertical_.describe("How much vertical knockback you take while kiting");
    chance_.describe("Chance of reducing knockback");
    ticks_.describe("How many ticks to wait before activating\nDoes not delay Kite");
    kite_mode_.describe("Increases knockback while not facing opponent");
    always_kite_.describe("Increase knockback regardless if not facing opponent");
    only_targeting_.describe("Only reduce knockback while being face to face with opponent");
    water_check_.describe("Won't reduce knockback if in water");
}

bool Velocity::roll_chance() const {
    const int roll = std::uniform_int_distribution<int>(0, 99)(engine());
    return roll >= 100.0 - chance_.value();
}

Velocity::Scale Velocity::reduced() {
    double horizontal = horizontal_.value();
    double vertical = vertical_.value();
    const double jitter = std::uniform_real_distribution<double>(0.0, 1.0)(engine());
    if (horizontal > 0.0) {
        horizontal = std::min(100.0, horizontal + 5.0 * jitter);
    }
    if (vertical > 0.0) {
        vertical += 5.0 * jitter;
        if (vertical >= 90.0) {
            vertical = 100.0;
        }
    }
    return {horizontal / 100.0, vertical / 100.0};
}

Velocity::Action Velocity::decide(Facing facing, Scale& scale) {
    if (kite_mode_.value() && always_kite_.value()) {
        facing.target_facing_player = false;
    }
    if (!facing.player_facing_target && !facing.target_facing_player && !kite_mode_.value() &&
        only_targeting_.value()) {
        return Action::keep;
    }
    if (!roll_chance()) {
        return Action::keep;
    }
    if (facing.player_facing_target && !facing.target_facing_player && kite_mode_.value()) {
        scale = {kite_horizontal_.value() / 100.0, kite_vertical_.value() / 100.0};
        return Action::scale;
    }
    if (ticks_.value() > 0.0) {
        return Action::delay;
    }
    scale = reduced();
    return Action::scale;
}

int Velocity::delay_ticks() const {
    return static_cast<int>(ticks_.value());
}

bool Velocity::water_check() const {
    return water_check_.value();
}

std::string Velocity::detailed_suffix() const {
    return horizontal_.display() + "h " + vertical_.display() + "v";
}

const Registration<Velocity> registration;

}
