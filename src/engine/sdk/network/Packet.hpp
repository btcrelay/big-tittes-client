#pragma once

#include <cstdint>

namespace bigtittes::engine::sdk::network {

// std::shared_ptr<Packet> as both ABIs lay it out: object pointer, then control block
struct SharedPacket {
    void* packet = nullptr;
    void* control = nullptr;
};

// MinecraftPackets::createPacket; the packet is kept alive for the process lifetime
[[nodiscard]] SharedPacket create_packet(int id);
// the packet type's dispatcher handle(dispatcher, source, callback, shared_ptr*), or 0
[[nodiscard]] std::uintptr_t handle_function(int id);

}
