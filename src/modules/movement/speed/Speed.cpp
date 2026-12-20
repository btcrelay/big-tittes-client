#include "modules/movement/speed/Speed.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

Speed::Speed() : Base("movement.speed", "Speed", Category::movement) {
    describe("Increases your movement with various methods.");
    mode_.describe("Ground - Moves faster without jumping\nBhop - Jumps every time you land while moving");
    speed_.describe("Horizontal speed in blocks per tick while moving");
}

std::string Speed::simple_suffix() const {
    return std::string(mode_.value());
}

const Registration<Speed> registration;

}
