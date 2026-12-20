#include "engine/sdk/network/RemoveActor.hpp"

#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/Handler.hpp"
#include "engine/sdk/network/Packet.hpp"

namespace bigtittes::engine::sdk::network {
namespace {

constexpr int kRemoveActor = 0x0E;

}

bool remove_client_actor(std::int64_t unique_id) {
    const auto packet = reinterpret_cast<std::uintptr_t>(create_packet(kRemoveActor).packet);
    if (packet == 0 || client_handler().callback == 0) {
        return false;
    }
    entity::write_bytes(packet + layout::AddPlayer::RemoveUniqueId, &unique_id, sizeof(unique_id));
    return handle_as_server(layout::AddPlayer::RemoveHandlerSlot, packet);
}

}
