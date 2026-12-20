#include "modules/visual/instantInventory/InstantInventory.hpp"

#include "engine/sdk/Offsets.hpp"
#include "modules/Manager.hpp"
#include "platform/config/Profile.hpp"

namespace bigtittes::client::feature::impl::visual {

InstantInventory::InstantInventory()
    : Base("visual.instant_inventory", "Instant Inventory", Category::visual) {
    platform::config::migrate_module_settings("game.instant_inventory", id());
    reload(true);
    active_.store(is_enabled());
    describe("Opens your inventory immediately and skips menu transition animations");
}

bool InstantInventory::available() const {
#if defined(BIGTITTES_NATIVE_INSTANT_INVENTORY)
    return offsets::ClientInstance::InventoryRequestSent != 0 && offsets::UIScene::Enter != 0 &&
        offsets::UIScene::Exit != 0;
#else
    return false;
#endif
}

const Registration<InstantInventory> registration;

}
