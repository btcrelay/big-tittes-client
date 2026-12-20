#include "modules/hud/fps/Fps.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

Fps::Fps() : Base("overlay.fps", "FPS", Category::hud) {
    describe("Shows your current frames per second");
    background_.describe("Draws a dark background behind the overlay");
}

const Registration<Fps> registration;

}
