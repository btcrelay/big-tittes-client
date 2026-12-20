#include "modules/overlay/inventory/Inventory.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::overlay {

Inventory::Inventory() : Base("overlay.inventory", "Inventory", Category::overlay) {
    describe("Shows the contents of your inventory on screen");
    background_.describe("Renders the background behind the inventory");
    show_hotbar_.describe("Renders the hotbar slots below the inventory");
}

const Registration<Inventory> registration;

}
