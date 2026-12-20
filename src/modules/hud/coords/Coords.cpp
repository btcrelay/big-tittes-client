#include "modules/hud/coords/Coords.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

Coords::Coords() : Base("overlay.coords", "Coords", Category::hud) {
    describe("Shows your current XYZ coordinates");
    display_type_.describe("Horizontal: coordinates on one row\nVertical: one coordinate per row");
    background_.describe("Draws a dark background behind the overlay");
}

const Registration<Coords> registration;

}
