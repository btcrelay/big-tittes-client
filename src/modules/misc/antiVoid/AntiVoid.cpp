#include "modules/misc/antiVoid/AntiVoid.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

AntiVoid::AntiVoid() : Base("misc.antivoid", "AntiVoid", Category::misc) {
    describe("Helps you with your Parkinson's\nPrevents you from falling into the void.");
    speed_check_.describe("Ignore falling when Speed is enabled.");
    fall_distance_.describe("The amount of blocks to fall before attempting to lag back.");
}

const Registration<AntiVoid> registration;

}
