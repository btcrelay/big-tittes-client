#include "modules/misc/pearlCatch/PearlCatch.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

PearlCatch::PearlCatch() : Base("misc.pearlcatch", "PearlCatch", Category::misc) {
    describe("Throws a pearl, then throws a wind charge to catch it");
    aim_mode_.describe(
        "Upward - throws the pearl straight up\nCurrent aim - throws the wind charge where you were looking");
    aim_speed_.describe("How fast the throws are aimed");
    silent_aim_.describe("Aims the throws without moving your camera");
    charge_delay_.describe("Ticks to wait after the pearl before throwing the wind charge");
}

const Registration<PearlCatch> registration;

}
