#include "engine/sdk/world/Session.hpp"

#include "engine/memory/Access.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Local.hpp"

#include <chrono>
#include <mutex>

namespace bigtittes::engine::sdk::world {
namespace {

using Clock = std::chrono::steady_clock;

std::mutex tick_mutex;
LocalPlayer tick_player;
Clock::time_point server_ticked_at;

bool recently_ticked(LocalPlayer player) {
    std::lock_guard lock(tick_mutex);
    return tick_player == player && Clock::now() - server_ticked_at < std::chrono::seconds(1);
}

template <typename T>
bool read_field(std::uintptr_t base, std::uintptr_t offset, T& value) {
    return base != 0 && memory::read(base + offset, &value, sizeof(value));
}

ClientInstance session_client(LocalPlayer player) {
    const auto client = actor::local_client();
    return client ? client : actor::client_of(player);
}

}

void note_local_server_tick() {
    const auto player = actor::local_player();
    std::lock_guard lock(tick_mutex);
    tick_player = player;
    server_ticked_at = Clock::now();
}

WorldKind world_kind(LocalPlayer local_player) {
    if (!local_player) {
        return WorldKind::none;
    }
    std::uintptr_t game = 0;
    std::uintptr_t multiplayer = 0;
    std::uint8_t hosting = 0;
    if (!read_field(session_client(local_player).address(), layout::Session::Game, game) ||
        !read_field(game, layout::Session::Multiplayer, multiplayer) ||
        !read_field(multiplayer, layout::Session::Hosting, hosting)) {
        return recently_ticked(local_player) ? WorldKind::local : WorldKind::none;
    }
    if (hosting != 0) {
        return WorldKind::local;
    }
    std::uintptr_t realm = 0;
    std::int32_t realm_id = 0;
    // The game reads the ID under its session mutex. Treat an unavailable read as indeterminate.
    const bool realm_known = read_field(multiplayer, layout::Session::RealmSession, realm) &&
        read_field(realm, layout::Session::RealmId, realm_id);
    if (realm_known && realm_id != 0) {
        return WorldKind::realm;
    }
    if (recently_ticked(local_player)) {
        return WorldKind::local;
    }
    return realm_known ? WorldKind::server : WorldKind::none;
}

bool RemoteSessionCheck::confirmed(LocalPlayer player) {
    const auto kind = world_kind(player);
    if (kind != WorldKind::realm && kind != WorldKind::server) {
        player_ = {};
        return false;
    }

    // The local server can stop ticking before the client stops processing turns.
    const auto now = Clock::now();
    if (player_ != player || now - last_checked_ > std::chrono::seconds(1)) {
        player_ = player;
        since_ = now;
    }
    last_checked_ = now;
    return now - since_ >= std::chrono::seconds(2);
}

}
