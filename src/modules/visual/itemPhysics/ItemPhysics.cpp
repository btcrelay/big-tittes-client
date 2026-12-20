#include "engine/sdk/Offsets.hpp"

#if defined(BIGTITTES_ITEM_PHYSICS)

#include "modules/visual/itemPhysics/ItemPhysics.hpp"

#include "modules/Manager.hpp"

#include <cmath>

namespace bigtittes::client::feature::impl::visual {

ItemPhysics::ItemPhysics() : Base("visual.itemphysics", "Item Physics", Category::visual) {
    describe("Dropped items tumble in the air and settle flat when they land");
    scale_.describe("Size of dropped items in the world");
}

void ItemPhysics::render() {
    const auto value = static_cast<float>(scale_.value());
    // The item renderer can read this from a game render worker.
    render_scale_.store(std::isfinite(value) ? value : kDefaultScale, std::memory_order_relaxed);
}

const Registration<ItemPhysics> registration;

}

#endif
