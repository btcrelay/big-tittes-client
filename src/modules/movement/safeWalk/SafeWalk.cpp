#include "modules/movement/safeWalk/SafeWalk.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

SafeWalk::SafeWalk() : Base("movement.safewalk", "SafeWalk", Category::movement) {
    describe("Helps you from falling off the edge.");
    direction_check_.describe("Checks if you're walking forwards and it'll allow you to walk off the edge");
}

const Registration<SafeWalk> registration;

}
