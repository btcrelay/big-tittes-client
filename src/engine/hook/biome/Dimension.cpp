#include "engine/hook/Manager.hpp"

#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Status.hpp"
#include "engine/sdk/world/Block.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::biome {
namespace {

using Clock = std::chrono::steady_clock;

Clock::time_point checked_at{};

// chunk lookups belong on the game thread, so the hud reads a name refreshed here a few times a second
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    const auto now = Clock::now();
    if (now - checked_at < std::chrono::milliseconds(250)) {
        return;
    }
    checked_at = now;
    const auto status = sdk::actor::local_status();
    if (!status.valid) {
        return;
    }
    const std::uintptr_t found =
        sdk::world::biome_at(local_player_ref, static_cast<int>(std::floor(status.x)), static_cast<int>(std::floor(status.y)),
                             static_cast<int>(std::floor(status.z)));
    sdk::world::set_player_biome(sdk::world::biome_name(found));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
