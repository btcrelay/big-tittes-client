#include "modules/misc/windCharge/WindCharge.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

WindCharge::WindCharge() : Base("misc.windcharge", "WindCharge", Category::misc) {
    describe("Automatically uses a wind charge");
    aim_speed_.describe("How fast the look turns down before the throw");
    silent_aim_.describe("Looks down without moving your camera");
}

const Registration<WindCharge> registration;

}
