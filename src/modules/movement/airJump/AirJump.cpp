#include "modules/movement/airJump/AirJump.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

AirJump::AirJump() : Base("movement.airjump", "AirJump", Category::movement) {
    describe("Lets you jump again while in the air");
}

const Registration<AirJump> registration;

}
