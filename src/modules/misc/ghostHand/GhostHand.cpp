#include "modules/misc/ghostHand/GhostHand.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

GhostHand::GhostHand() : Base("misc.ghost_hand", "GhostHand", Category::misc) {
    describe("Right click a wall to open the chest, barrel or other container right behind it.");
}

const Registration<GhostHand> registration;

}
