#include "modules/misc/chestSteal/ChestSteal.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

ChestSteal::ChestSteal() : Base("misc.cheststeal", "ChestSteal", Category::misc) {
    describe("Take items upon opening a chest");
    check_menu_.describe("This will attempt to ignore Menus such as\nServer selectors, and settings inventory "
                         "menus\nThis may not work 100% on all servers");
    best_only_.describe("Only takes an item if it is better than what you have equipped.");
    keep_open_.describe("Keep chest open after clearing");
    shuffle_.describe("Take items in a random order");
    click_delay_.describe("Delay between each item taken");
    blacklisted_.describe("Items that will never be taken");
}

const Registration<ChestSteal> registration;

}
