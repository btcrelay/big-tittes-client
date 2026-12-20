#include "modules/player/invCleaner/InvCleaner.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

InvCleaner::InvCleaner() : Base("player.invcleaner", "InvCleaner", Category::player) {
    describe("Cleans blacklisted items from your inventory");
    activation_.describe(
        "On Key cleans once when you press the bind, then turns off\nToggle keeps cleaning while it's on");
    delay_.describe("Delay between each click");
    open_inventory_.describe("Opens your inventory when cleaning.");
    inventory_only_.describe("Only cleans while your inventory is open.");
    best_items_.describe("Keeps the best set of armor, sword, axe, pickaxe and bow");
    remove_negative_potions_.describe("Will always throw out negative potions");
    remove_food_.describe("Remove Food except for Golden Apples");
    blacklisted_.describe("Items that are always thrown out");
    open_inventory_.depends_on(activation_, {0});
    inventory_only_.depends_on(activation_, {1});
}

const Registration<InvCleaner> registration;

}
