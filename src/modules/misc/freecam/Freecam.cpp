#include "modules/misc/freecam/Freecam.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {
namespace {

// the default multiplier of 3 flies at 11 blocks a second
constexpr float kBlocksPerMultiplier = 11.0F / 3.0F;

}

Freecam::Freecam() : Base("misc.freecam", "Freecam", Category::misc) {
    describe("Lets you fly and clip through walls freely\nwithout moving your player server-sided.");
    horizontal_speed_.describe("Horizontal speed multiplier");
    vertical_speed_.describe("Vertical speed multiplier");
}

float Freecam::horizontal_speed() const {
    return static_cast<float>(horizontal_speed_.value()) * kBlocksPerMultiplier;
}

float Freecam::vertical_speed() const {
    return static_cast<float>(vertical_speed_.value()) * kBlocksPerMultiplier;
}

const Registration<Freecam> registration;

}
