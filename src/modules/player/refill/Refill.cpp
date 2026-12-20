#include "modules/player/refill/Refill.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::player {

Refill::Refill() : Base("player.refill", "Refill", Category::player) {
    describe("Refills your hotbar with healing items.");
    allowed_items_.depends_on(hotbar_clear_);
    vertical_.describe("Takes the healing items column by column instead of row by row");
    scatter_.describe("Takes the healing items in a random order");
    hotbar_clear_.describe("Clears junk from your hotbar to refill.\nWhitelisted items will not be considered "
                           "junk\nOnly one stack of each non-junk item is kept");
    allowed_items_.describe("Items that are never junk\nAdd items or categories: swords, axes, pickaxes, shovels, "
                            "hoes, blocks, food, potions");
    delay_.describe("Delay between each click");
    type_.describe("Which healing items to refill: splash potions of healing, soups, or both");
}

const Registration<Refill> registration;

}
