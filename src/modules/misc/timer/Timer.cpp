#include "modules/misc/timer/Timer.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

Timer::Timer() : Base("misc.timer", "Timer", Category::misc) {
    describe("Modifies game timer");
    speed_.describe("How fast the game runs, 1 is normal");
}

const Registration<Timer> registration;

}
