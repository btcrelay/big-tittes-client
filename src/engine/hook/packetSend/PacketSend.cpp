#include "engine/hook/packetSend/PacketSend.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"

#include "engine/abi/String.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/Packet.hpp"

#include <atomic>
#include <cstring>

namespace bigtittes::engine::hook::impl::packet_send {
namespace {

constexpr std::size_t kMaxListeners = 64;
constexpr std::uintptr_t kReliability = 0x0C;
constexpr std::uintptr_t kCompressibility = 0x28;

Detour hook;
std::array<std::atomic<SendListener>, kMaxListeners> listeners{};

int packet_id(const std::string& data) {
    std::uint32_t value = 0;
    for (std::size_t index = 0, shift = 0; index < data.size() && shift < 35; ++index, shift += 7) {
        value |= static_cast<std::uint32_t>(data[index] & 0x7F) << shift;
        if ((data[index] & 0x80) == 0) {
            break;
        }
    }
    return static_cast<int>(value & 0x3FF);
}

// NetworkSystem::_sendInternal: the bytes are the system's scratch string and the packet a temporary, so a kept
// packet is a copy of everything the send needs
void on_send(void* system, const void* identifier, const void* packet, const abi::String* data) {
    if (data == nullptr || packet == nullptr || identifier == nullptr) {
        hook.call<void>(system, identifier, packet, data);
        return;
    }
    Outgoing outgoing;
    outgoing.data = abi::to_string(*data);
    outgoing.id = packet_id(outgoing.data);
    outgoing.system = system;
    sdk::entity::read_bytes(reinterpret_cast<std::uintptr_t>(packet) + kReliability, &outgoing.reliability,
                            sizeof(outgoing.reliability));
    sdk::entity::read_bytes(reinterpret_cast<std::uintptr_t>(packet) + kCompressibility, &outgoing.compressibility,
                            sizeof(outgoing.compressibility));
    std::memcpy(outgoing.identifier.data(), identifier, outgoing.identifier.size());
    for (auto& slot : listeners) {
        if (const SendListener listener = slot.load(); listener != nullptr && listener(outgoing)) {
            return;
        }
    }
    hook.call<void>(system, identifier, packet, data);
}

void install() {
    if (!hook) {
        hook.attach(memory::resolve<void>(offsets::NetworkSystem::SendInternal), reinterpret_cast<void*>(&on_send));
    }
}

void remove() {
    hook.detach();
}

}

void listen_send(SendListener listener) {
    for (auto& slot : listeners) {
        SendListener empty = nullptr;
        if (slot.load() == listener || slot.compare_exchange_strong(empty, listener)) {
            return;
        }
    }
}

// a real packet object goes along for the send observers, carrying the original reliability and compression
void resend(const Outgoing& packet) {
    const sdk::network::SharedPacket shared = sdk::network::create_packet(packet.id);
    const auto object = reinterpret_cast<std::uintptr_t>(shared.packet);
    if (object == 0 || packet.system == nullptr) {
        return;
    }
    sdk::entity::write_bytes(object + kReliability, &packet.reliability, sizeof(packet.reliability));
    sdk::entity::write_bytes(object + kCompressibility, &packet.compressibility, sizeof(packet.compressibility));
    abi::String data = abi::make_string(packet.data);
    hook.call<void>(packet.system, packet.identifier.data(), shared.packet, &data);
    abi::release(data);
}

const Registration registration{install, nullptr, remove};

}
