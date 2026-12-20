#include "modules/hud/clock/Clock.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

Clock::Clock() : Base("overlay.clock", "Clock", Category::hud) {
    describe("Draws a clock with the current real-world time");
    clock_type_.describe("Analog: draws a clock face\nDigital: draws the time as numbers");
    show_date_.describe("Shows the day and date next to the time");
    use_24_hour_.describe("Uses 24 hour time instead of am/pm");
    background_.describe("Draws a dark background behind the overlay");
}

const Registration<Clock> registration;

}
