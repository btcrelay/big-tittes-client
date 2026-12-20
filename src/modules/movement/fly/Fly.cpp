#include "modules/movement/fly/Fly.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

Fly::Fly() : Base("movement.fly", "Fly", Category::movement) {
    describe("Makes you go zoom.");
    speed_.depends_on(mode_, {0});
    vertical_speed_.depends_on(mode_, {0});
    mode_.describe(
        "Motion - Makes you go zoom\nBDS - Lets you airjump or fly. Only for singleplayer, realms and BDS servers");
    speed_.describe("Speed for Normal fly mode.");
    vertical_speed_.describe("Speed for Normal vertical fly mode.");
}

std::string Fly::simple_suffix() const {
    return std::string(mode_.value());
}

const Registration<Fly> registration;

}
