#include "modules/hud/compass/Compass.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

Compass::Compass() : Base("overlay.compass", "Compass", Category::hud) {
    describe("Shows a compass indicating your direction");
    background_.describe("Draws a dark background behind the overlay");
}

const Registration<Compass> registration;

}
