#include "modules/misc/shulkerNesting/ShulkerNesting.hpp"

#include "modules/Manager.hpp"
#include "engine/sdk/Offsets.hpp"

namespace bigtittes::client::feature::impl::misc {

ShulkerNesting::ShulkerNesting()
    : Base("misc.shulkernesting", "Shulker Nesting", Category::misc) {
    describe("Allows putting shulkers inside shulkers on the client; servers may reject the move");
}

bool ShulkerNesting::available() const {
    return offsets::ShulkerBoxContainer::CanPlaceItem != 0;
}

const Registration<ShulkerNesting> registration;

}
