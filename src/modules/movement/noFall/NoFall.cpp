#include "modules/movement/noFall/NoFall.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::movement {

NoFall::NoFall() : Base("movement.nofall", "NoFall", Category::movement) {
    describe("Prevents taking fall damage.\nThis may not bypass AntiCheats.");
    mode_.describe("NoFall method to prevent you from taking fall damage.\nNormal - Works on vanilla/some anti-cheats "
                   "(Does not Bypass AntiCheat)\n"
                   "AntiCheat - Works and bypasses on various anti-cheats");
}

std::string NoFall::simple_suffix() const {
    return std::string(mode_.value());
}

bool NoFall::anti_cheat() const {
    return mode_.index() == 1;
}

const Registration<NoFall> registration;

}
