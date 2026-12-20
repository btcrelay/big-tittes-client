#include "modules/misc/invWalk/InvWalk.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

InvWalk::InvWalk() : Base("misc.invwalk", "InvWalk", Category::misc) {
    describe("Walk and look around in UI's\nUse arrow keys to look around\nDoes not bypass some anti-cheats!");
    inventory_only_.describe("Only moves you when in inventory/pause screen.\nIgnores any chests/containers.");
    sneak_.describe("Takes sneaking input");
    rotate_.describe("Rotates your head with the arrow keys.");
}

const Registration<InvWalk> registration;

}
