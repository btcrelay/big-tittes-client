#include "engine/sdk/network/Packet.hpp"

#include "engine/abi/Call.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"

namespace bigtittes::engine::sdk::network {

// msvc returns the shared_ptr through a caller-provided first argument
SharedPacket create_packet(int id) {
    SharedPacket shared;
    using Create = void*(BIGTITTES_GAME_CALL*)(SharedPacket * out, int id);
    if (auto* create = memory::resolve<void>(offsets::MinecraftPackets::CreatePacket)) {
        reinterpret_cast<Create>(create)(&shared, id);
    }
    return shared;
}

}
