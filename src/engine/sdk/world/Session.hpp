#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <chrono>
#include <cstdint>

namespace bigtittes::engine::sdk::world {

enum class WorldKind : std::uint8_t {
    none,
    local,
    realm,
    server,
};

// none when there is no local player or the session cannot be determined
[[nodiscard]] WorldKind world_kind(LocalPlayer local_player);
// the integrated server's tick reports in here, a local world even when the game does not count itself as hosting
void note_local_server_tick();

class RemoteSessionCheck {
public:
    // Pass an empty player when gameplay is paused or the feature is inactive.
    [[nodiscard]] bool confirmed(LocalPlayer player);

private:
    using Clock = std::chrono::steady_clock;
    LocalPlayer player_;
    Clock::time_point since_{};
    Clock::time_point last_checked_{};
};

}
