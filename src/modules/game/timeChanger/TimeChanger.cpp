#include "modules/game/timeChanger/TimeChanger.hpp"

#include "modules/Manager.hpp"
#include <cmath>

namespace bigtittes::client::feature::impl::game {

TimeChanger::TimeChanger() : Base("game.time_changer", "Time Changer", Category::game) {
    describe("Sets the in-game world time");
    time_.describe("Hour of the day to show");
}

int TimeChanger::ticks() const {
    double hours = time_.value() - 6.0;
    if (hours < 0.0) {
        hours += 24.0;
    }
    return static_cast<int>(std::lround(hours * 1000.0));
}

const Registration<TimeChanger> registration;

}
