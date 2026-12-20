#include "modules/misc/packSwitcher/PackSwitcher.hpp"

#include "modules/Manager.hpp"
#include "engine/sdk/Offsets.hpp"

namespace bigtittes::client::feature::impl::misc {

PackSwitcher::PackSwitcher() : Base("misc.packswitcher", "PackSwitcher", Category::misc) {
    describe("Lets you turn global resource packs on and off from the game's own settings while you're in a world");
}

bool PackSwitcher::available() const {
    return offsets::ResourcePacks::PressGate != 0;
}

const Registration<PackSwitcher> registration;

}
