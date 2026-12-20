#include "engine/sdk/network/FakePlayer.hpp"

#include "engine/abi/Call.hpp"
#include "engine/abi/String.hpp"
#include "engine/memory/Access.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/Handler.hpp"
#include "engine/sdk/network/Packet.hpp"

#include <atomic>
#include <random>

namespace bigtittes::engine::sdk::network {
namespace {

constexpr int kAddPlayer = 0x0C;
constexpr int kRemoveActor = 0x0E;
// far from anything a server hands out, so the handler never replaces a real entity. each spawn takes the next one,
// a copy that somehow outlived its remove never shares an id with the new one
constexpr std::int64_t kFirstFakeId = 0x7FFFFFFF00C0FFEE;
constexpr std::int32_t kSurvival = 0;

std::atomic<std::int64_t> last_fake_id{kFirstFakeId};
std::int64_t spawned_id = 0;
LocalPlayer spawned_owner;

bool dispatch(const ClientHandler& handler, SharedPacket& shared) {
    const auto packet = reinterpret_cast<std::uintptr_t>(shared.packet);
    std::uintptr_t dispatcher = 0;
    std::uintptr_t table = 0;
    std::uintptr_t handle = 0;
    if (handler.callback == 0 || handler.source == 0 || packet == 0 ||
        !entity::read_bytes(packet + layout::Packet::Handler, &dispatcher, sizeof(dispatcher)) || dispatcher == 0 ||
        !entity::read_bytes(dispatcher, &table, sizeof(table)) || table == 0 ||
        !entity::read_bytes(table + layout::Packet::HandleSlot, &handle, sizeof(handle)) || !memory::in_image(handle)) {
        return false;
    }

    // The 26.70 removal handler receives a shared packet. Let each native dispatcher supply its own argument form.
    using Handle = void(BIGTITTES_GAME_CALL*)(std::uintptr_t, std::uintptr_t, std::uintptr_t, SharedPacket*);
    reinterpret_cast<Handle>(handle)(dispatcher, handler.source, handler.callback, &shared);
    return true;
}

bool clear_fake(const ClientHandler& handler) {
    if (spawned_id == 0)
        return true;

    if (spawned_owner == actor::local_player()) {
        if (handler.callback == 0 || handler.source == 0)
            return false;
        auto shared = create_packet(kRemoveActor);
        const auto packet = reinterpret_cast<std::uintptr_t>(shared.packet);
        if (packet == 0 ||
            !entity::write_bytes(packet + layout::AddPlayer::RemoveUniqueId, &spawned_id, sizeof(spawned_id)) ||
            !dispatch(handler, shared)) {
            return false;
        }
    }
    spawned_id = 0;
    spawned_owner = {};
    return true;
}

}

bool spawn_fake_player(std::string_view name, const std::array<float, 3>& feet, float pitch, float yaw) {
    if constexpr (layout::AddPlayer::HandlerSlot == 0) {
        return false;
    }
    const ClientHandler handler = client_handler();
    if (handler.callback == 0 || handler.source == 0 || !clear_fake(handler)) {
        return false;
    }
    auto shared = create_packet(kAddPlayer);
    const auto packet = reinterpret_cast<std::uintptr_t>(shared.packet);
    if (packet == 0) {
        return false;
    }
    // a fresh uuid: the handler first removes any player already holding the packet's uuid, which would be us
    static std::mt19937_64 random{std::random_device{}()};
    const std::uint64_t uuid[2]{random(), random()};
    const float rotation[2]{pitch, yaw};
    const std::int64_t id = last_fake_id.fetch_add(1, std::memory_order_relaxed) + 1;
    if (!entity::write_bytes(packet + layout::AddPlayer::Uuid, uuid, sizeof(uuid)) ||
        !abi::write_string(packet + layout::AddPlayer::Name, name) ||
        !entity::write_bytes(packet + layout::AddPlayer::RuntimeId, &id, sizeof(id)) ||
        !entity::write_bytes(packet + layout::AddPlayer::Position, feet.data(), sizeof(float) * 3) ||
        !entity::write_bytes(packet + layout::AddPlayer::Rotation, rotation, sizeof(rotation)) ||
        !entity::write_bytes(packet + layout::AddPlayer::HeadYaw, &yaw, sizeof(yaw)) ||
        !entity::write_bytes(packet + layout::AddPlayer::GameType, &kSurvival, sizeof(kSurvival)) ||
        !entity::write_bytes(packet + layout::AddPlayer::UniqueId, &id, sizeof(id)) || !dispatch(handler, shared)) {
        return false;
    }
    std::uint8_t handled = 0;
    if (!entity::read_byte(packet + layout::AddPlayer::Handled, handled) || handled != 1) {
        return false;
    }
    spawned_id = id;
    spawned_owner = actor::local_player();
    return true;
}

bool is_fake_player(std::uint64_t runtime_id) {
    return runtime_id > static_cast<std::uint64_t>(kFirstFakeId) &&
        runtime_id <= static_cast<std::uint64_t>(last_fake_id.load(std::memory_order_relaxed));
}

void remove_fake_player() {
    (void)clear_fake(client_handler());
}

}
