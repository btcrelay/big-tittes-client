#include "modules/combat/reach/Reach.hpp"

#include "modules/Manager.hpp"
#include "engine/math/Random.hpp"

#include <random>

namespace bigtittes::client::feature::impl::combat {
namespace {

constexpr auto kAdvancedHold = std::chrono::milliseconds(500);

}

Reach::Reach() : Base("combat.reach", "Reach", Category::combat) {
    describe("Extends attack reach");
    disadvantage_.depends_on(misplace_);
    chance_mode_.describe("Advanced: rolls the chance every half second\nNormal: rolls the chance on every hit");
    range_.describe("The range in which your reach will be increased to.");
    chance_.describe("The chance of reach taking affect when hitting an opponent");
    misplace_.describe(
        "Pulls players towards you rather than giving you extra reach distance. Uses the minimum slider value.");
    disadvantage_.describe("Moves misplaced players in opposite direction. Useful for framing other players");
    vertical_check_.describe("Prevents hitting players which are y0.2 above or below you\nfor more legitimate use");
    only_sprinting_.describe("Only give extra reach while sprinting");
    disable_in_water_.describe("Won't give any extra reach while standing in water");
}

bool Reach::roll() const {
    std::mt19937& engine = bigtittes::engine::logic::random_engine();
    return chance_.value() > static_cast<double>(std::uniform_int_distribution<int>(0, 99)(engine));
}

bool Reach::should_extend() {
    if (chance_mode_.index() == 1) {
        return roll();
    }
    const auto now = std::chrono::steady_clock::now();
    if (now - rolled_at_ >= kAdvancedHold) {
        active_ = roll();
        rolled_at_ = now;
    }
    return active_;
}

double Reach::reach_distance() {
    return reach_distance(Conditions{});
}

double Reach::reach_distance(const Conditions& conditions) {
    if (!is_enabled() || misplace_.value() || (only_sprinting_.value() && !conditions.sprinting) ||
        (disable_in_water_.value() && conditions.in_water) ||
        (vertical_check_.value() && !conditions.level_with_target) || !should_extend()) {
        return vanilla_distance;
    }
    return range_.random();
}

double Reach::misplace_amount() const {
    if (!is_enabled() || !misplace_.value()) {
        return 0.0;
    }
    const double amount = range_.low() - vanilla_distance;
    return disadvantage_.value() ? -amount : amount;
}

bool Reach::vertical_check() const {
    return vertical_check_.value();
}

double Reach::maximum_range() const {
    return range_.high();
}

std::string Reach::detailed_suffix() const {
    return range_.display();
}

const Registration<Reach> registration;

}
