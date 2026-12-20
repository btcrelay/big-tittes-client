#include "modules/player/autoHotbar/AutoHotbar.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

AutoHotbar::AutoHotbar() : Base("player.autohotbar", "AutoHotbar", Category::player) {
    describe("Automatically arranges hotbar to your liking.\nDoes not work in creative.");
    open_inventory_.depends_on(activation_, {1});
    activation_.describe(
        "On Key arranges the hotbar once when the bind is pressed\nToggle keeps it arranged while enabled");
    open_inventory_.describe("Opens your inventory to arrange the hotbar");
    delay_.describe("Delay between each click");
    hotbar_.describe("Hotbar layouts: add one, click it to select it, click the selected one to pick its items");
}

const Registration<AutoHotbar> registration;

}
