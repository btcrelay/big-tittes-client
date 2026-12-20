#include "modules/misc/fastPlace/FastPlace.hpp"

#include "modules/Manager.hpp"

namespace bigtittes::client::feature::impl::misc {

FastPlace::FastPlace() : Base("misc.fastplace", "FastPlace", Category::misc) {
    describe("Changes the block place delay.");
    held_item_.describe("What kind of items should FastPlace function with?\nAll - All items/blocks\nBlocks - All "
                        "blocks\nProjectiles - Snowballs, eggs, splash and lingering potions");
    delay_.describe("Ticks between each place while holding right click");
}

const Registration<FastPlace> registration;

}
