#include "engine/sdk/actor/Local.hpp"

#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <array>
#include <atomic>
#include <mutex>

namespace bigtittes::engine::sdk::actor {
namespace {

std::atomic<LocalPlayer> player;
std::atomic<ClientInstance> client;
std::atomic<std::uint32_t> knockbacks{0};
std::mutex motion_mutex;
std::array<float, 3> motion_value{};

}

LocalPlayer local_player() {
    return player.load(std::memory_order_acquire);
}

void set_local_player(LocalPlayer value) {
    player.store(value, std::memory_order_release);
}

ClientInstance client_of(LocalPlayer player) {
    std::uintptr_t address = 0;
    if (!player || layout::Block::LocalPlayerClient == 0 ||
        !entity::read_bytes(player.address() + layout::Block::LocalPlayerClient, &address, sizeof(address))) {
        return {};
    }
    return ClientInstance::from_address(address);
}

Level level_of(LocalPlayer player) {
    std::uintptr_t address = 0;
    if (!player || !entity::read_bytes(player.address() + layout::Hit::PlayerLevel, &address, sizeof(address))) {
        return {};
    }
    return Level::from_address(address);
}

// Platforms can either supply the client directly or resolve it from the local player.
ClientInstance local_client() {
    const auto known = client.load(std::memory_order_acquire);
    return known ? known : client_of(local_player());
}

void set_local_client(ClientInstance value) {
    client.store(value, std::memory_order_release);
}

void note_local_knockback() {
    knockbacks.fetch_add(1, std::memory_order_acq_rel);
}

std::uint32_t local_knockbacks() {
    return knockbacks.load(std::memory_order_acquire);
}

void note_local_motion(std::span<const float, 3> motion) {
    std::lock_guard lock(motion_mutex);
    motion_value = {motion[0], motion[1], motion[2]};
}

std::array<float, 3> last_local_motion() {
    std::lock_guard lock(motion_mutex);
    return motion_value;
}

}
