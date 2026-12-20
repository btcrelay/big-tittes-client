#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/game/noHurtCam/NoHurtCam.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <cstdint>

namespace bigtittes::engine::hook::impl::game {
namespace {

using client::feature::impl::game::NoHurtCam;

// ActorEvent "hurt": the server telling us we got hit is what starts the camera shake
constexpr std::uint8_t kEventHurt = 2;

bool on_receive(int id, std::uintptr_t packet) {
    if (id != packet_receive::actor_event) {
        return false;
    }
    const auto* module = client::feature::Manager::instance().find<NoHurtCam>();
    std::uint8_t event = 0;
    return module != nullptr && module->is_enabled() &&
        sdk::entity::read_byte(packet + packet_receive::actor_event_id, event) && event == kEventHurt &&
        packet_receive::targets_local(packet);
}

void install() {
    packet_receive::listen_receive(&on_receive);
}

}

const Registration hurt_cam{install, nullptr, nullptr};

}
