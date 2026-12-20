#include "engine/sdk/network/Packet.hpp"

#include "engine/abi/Call.hpp"
#include "engine/memory/Access.hpp"
#include "engine/sdk/Layout.hpp"

namespace bigtittes::engine::sdk::network {
namespace {

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return memory::read(address, &value, sizeof(value));
}

}

std::uintptr_t handle_function(int id) {
    const SharedPacket shared = create_packet(id);
    const auto packet = reinterpret_cast<std::uintptr_t>(shared.packet);
    std::uintptr_t table = 0;
    std::uintptr_t id_getter = 0;
    std::uintptr_t handler = 0;
    std::uintptr_t handler_table = 0;
    std::uintptr_t function = 0;
    using PacketId = int(BIGTITTES_GAME_CALL*)(void* packet);
    if (packet == 0 || !read(packet, table) || !read(table + layout::Packet::IdSlot, id_getter) || id_getter == 0 ||
        reinterpret_cast<PacketId>(id_getter)(shared.packet) != id ||
        !read(packet + layout::Packet::Handler, handler) || handler == 0 || !read(handler, handler_table) ||
        !read(handler_table + layout::Packet::HandleSlot, function)) {
        return 0;
    }
    return function;
}

}
