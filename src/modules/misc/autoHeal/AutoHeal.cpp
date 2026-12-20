#include "modules/misc/autoHeal/AutoHeal.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

AutoHeal::AutoHeal() : Base("misc.autoheal", "AutoHeal", Category::misc) {
    describe("Automatically heals for you when health is under threshold.");
    mode_.describe(
        "Silent uses the item without moving your selected slot\nLegit switches to it, uses it and switches back");
    soup_.describe("Uses soups to heal.");
    soup_items_.describe("Items used as soup\nAdd your server's heal item (like healing_heart) next to mushroom_stew");
    bowl_mode_.describe(
        "Stack keeps empty bowls together in one inventory slot\nThrow throws them out\nNone leaves them");
    bowl_slot_.describe(
        "The inventory slot empty bowls are stacked in\n1 to 9 is the top row, 19 to 27 the bottom row");
    potions_.describe("Uses splash healing potions to heal.");
    regen_.describe("Uses regeneration potions when available.");
    speed_.describe("Uses speed potions when available.");
    resistance_.describe("Uses resistance potions when available.");
    slot_.describe("The slot to fill a potion for autopot.");
    use_custom_.describe("Uses other custom healing items.\nUses the same delay as soup/potion.");
    healing_items_.describe("Custom items that heal you");
    replace_.describe("Refills empty slots with healing items.");
    health_.describe("Heals at or below this much health");
    delay_.describe("The delay to wait before healing again.");
    swap_delay_.describe("The delay between using the item and swapping back.");
    soup_items_.depends_on(soup_);
    bowl_mode_.depends_on(soup_);
    bowl_slot_.depends_on(bowl_mode_, {0});
    potions_.depends_on(mode_, {0});
    regen_.depends_on(potions_);
    speed_.depends_on(potions_);
    resistance_.depends_on(potions_);
    slot_.depends_on(potions_);
    healing_items_.depends_on(use_custom_);
    swap_delay_.depends_on(mode_, {1});
}

const Registration<AutoHeal> registration;

}
