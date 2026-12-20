#include "modules/player/throwpot/Throwpot.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

Throwpot::Throwpot() : Base("player.throwpot", "Throwpot", Category::player) {
    describe("Throws or consumes healing items automatically or upon pressing keybind");
    type_.describe("Which healing items to use: splash potions of healing, mushroom stew, or both");
    mode_.describe("Dynamic - uses only as many items as needed to heal as much as possible without over-healing\n"
                   "Single - Always uses one item, regardless of health");
    delay_.describe("Delay in milliseconds between items");
    scroll_.describe("Scrolls through the hotbar to each item instead of jumping to it");
    scroll_delay_.describe("Delay in milliseconds between each scrolled slot");
    random_.describe("Picks the items from the hotbar in a random order");
    throw_bowls_.describe("Throws soup bowls after consuming");
    scroll_delay_.depends_on(scroll_);
}

const Registration<Throwpot> registration;

}
