#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/visual/storageESP/StorageESP.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/world/BlockActors.hpp"

#include <chrono>
#include <cstdint>
#include <vector>

namespace bigtittes::engine::hook::impl::storage_esp {
namespace {

using client::feature::impl::visual::StorageESP;
using Clock = std::chrono::steady_clock;

// the reference walks every loaded block entity; 8 chunks around the player covers the usual render distance
constexpr int kChunkRadius = 8;
constexpr auto kInterval = std::chrono::milliseconds(50);

Clock::time_point scanned_at{};

// chunk maps belong to the game thread, so they're walked here once a tick and handed to the renderer
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* esp = client::feature::Manager::instance().find<StorageESP>();
    if (esp == nullptr || !esp->is_enabled()) {
        return;
    }
    const auto now = Clock::now();
    if (now - scanned_at < kInterval) {
        return;
    }
    scanned_at = now;
    std::vector<sdk::world::Storage> found;
    sdk::world::collect_storage(local_player_ref, kChunkRadius, found);
    esp->publish(std::move(found));
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, nullptr};

}
