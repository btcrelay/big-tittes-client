#include "modules/combat/hitSelect/HitSelect.hpp"

#include "modules/Manager.hpp"
#include "engine/math/Random.hpp"

#include <cmath>

namespace bigtittes::client::feature::impl::combat {

HitSelect::HitSelect() : Base("combat.hitselect", "HitSelect", Category::combat) {
    describe("Throws away clicks that wouldn't do anything so the ones that land count");
    preference_.depends_on(mode_, {1});
    mode_.describe("Pause - stops your clicks while the target you're on is still recovering from a hit\n"
                   "Active - holds your hits until the target's hurt time is about to run out");
    preference_.describe("KB reduction: Favors knockback reduction\nCritical hits: Favors critical hit frequency");
    chance_.describe("How often it steps in");
}

std::string HitSelect::simple_suffix() const {
    return std::string(mode_.value());
}

std::string HitSelect::detailed_suffix() const {
    return simple_suffix() + " " + std::to_string(static_cast<int>(std::lround(chance_.value()))) + "%";
}

bool HitSelect::should_trigger() const {
    std::mt19937& engine = bigtittes::engine::logic::random_engine();
    return chance_.value() >= std::uniform_real_distribution<double>(0.0, 100.0)(engine);
}

const Registration<HitSelect> registration;

}
