#include "engine/sdk/network/LevelEvent.hpp"

#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/Handler.hpp"
#include "engine/sdk/network/Packet.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::network {
namespace {

constexpr int kLevelEvent = 0x19;
constexpr std::int32_t kSimTimeScale = 3007;

}

bool set_sim_time_scale(float scale) {
    if constexpr (layout::LevelEvent::HandlerSlot == 0) {
        return false;
    }
    const SharedPacket shared = create_packet(kLevelEvent);
    const auto packet = reinterpret_cast<std::uintptr_t>(shared.packet);
    if (packet == 0) {
        return false;
    }
    const float position[3]{scale, 0.0F, 0.0F};
    entity::write_bytes(packet + layout::LevelEvent::EventId, &kSimTimeScale, sizeof(kSimTimeScale));
    entity::write_bytes(packet + layout::LevelEvent::Position, position, sizeof(position));
    return handle_as_server(layout::LevelEvent::HandlerSlot, packet);
}

}
