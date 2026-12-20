#include "engine/hook/packetReceive/PacketReceive.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/Packet.hpp"

#include <array>
#include <atomic>
#include <cstddef>

namespace bigtittes::engine::hook::impl::packet_receive {
namespace {

using sdk::network::SharedPacket;

constexpr std::size_t kMaxListeners = 64;
constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");

std::array<std::atomic<ReceiveListener>, kMaxListeners> listeners{};

bool dropped(int id, std::uintptr_t packet) {
    bool drop = false;
    // every listener sees the packet even after one asked to drop it, they also track state from it
    for (auto& slot : listeners) {
        if (const ReceiveListener listener = slot.load()) {
            drop = listener(id, packet) || drop;
        }
    }
    return drop;
}

template <int Id>
struct Handler {
    static inline Detour hook;

    static void handle(void* dispatcher, void* source, void* callback, SharedPacket* shared) {
        if (shared != nullptr && shared->packet != nullptr &&
            dropped(Id, reinterpret_cast<std::uintptr_t>(shared->packet))) {
            return;
        }
        hook.call<void>(dispatcher, source, callback, shared);
    }

    static void install() {
        if (const std::uintptr_t function = sdk::network::handle_function(Id); function != 0 && !hook) {
            hook.attach(reinterpret_cast<void*>(function), reinterpret_cast<void*>(&handle));
        }
    }
};

template <int... Ids>
struct Handlers {
    static void install() {
        (Handler<Ids>::install(), ...);
    }
    static void remove() {
        (Handler<Ids>::hook.detach(), ...);
    }
};

using All = Handlers<update_block, update_sub_chunk_blocks, move_player, actor_event, mob_equipment, player_hotbar, respawn, change_dimension, set_player_game_type,
                     correct_player_move_prediction, death_info>;

void install() {
    All::install();
}

void remove() {
    All::remove();
}

}

void listen_receive(ReceiveListener listener) {
    for (auto& slot : listeners) {
        ReceiveListener empty = nullptr;
        if (slot.load() == listener || slot.compare_exchange_strong(empty, listener)) {
            return;
        }
    }
}

bool targets_local(std::uintptr_t packet) {
    const std::uintptr_t player = sdk::actor::local_player().address();
    std::uint64_t target = 0;
    std::uint64_t self = 0;
    return player != 0 && sdk::entity::read_bytes(packet + runtime_id, &target, sizeof(target)) &&
        sdk::entity::read_bytes(sdk::entity::find_component(sdk::Actor::from_address(player), kRuntimeId, sizeof(self)), &self, sizeof(self)) &&
        self != 0 && target == self;
}

const Registration registration{install, nullptr, remove};

}
