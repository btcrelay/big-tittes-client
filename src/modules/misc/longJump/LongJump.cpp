#include "modules/misc/longJump/LongJump.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

LongJump::LongJump() : Base("misc.longjump", "LongJump", Category::misc) {
    describe("Does not work on a advanced anti-cheat servers.");
    boost_.describe("How much faster than walking the jump starts");
    toggle_.describe("Toggles off after touching the ground.");
}

const Registration<LongJump> registration;

}
