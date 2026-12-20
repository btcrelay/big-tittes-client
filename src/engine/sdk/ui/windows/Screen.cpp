#include "engine/sdk/ui/Screen.hpp"

#include "engine/abi/Call.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/Offsets.hpp"

namespace bigtittes::engine::sdk::ui {

bool open_inventory(LocalPlayer player) {
    using OpenInventory = void(BIGTITTES_GAME_CALL*)(std::uintptr_t, bool);
    auto* open = reinterpret_cast<OpenInventory>(memory::resolve<void>(offsets::ClientInstance::OpenInventory));
    const auto client = actor::client_of(player);
    if (!open || !client) {
        return false;
    }
    open(client.address(), false);
    return true;
}

}
