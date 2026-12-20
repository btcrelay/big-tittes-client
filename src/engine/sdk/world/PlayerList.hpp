#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <array>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace bigtittes::engine::sdk::world {

struct PlayerSkin {
    std::uint32_t width = 0;
    std::uint32_t height = 0;
    std::vector<std::uint8_t> rgba;
    std::uint64_t hash = 0;
    bool slim = false;
};

struct PlayerEntry {
    std::string name;
    std::array<std::uint8_t, 8 * 8 * 4> face_rgba{};
    bool has_face = false;
    std::shared_ptr<const PlayerSkin> skin;
};

// every name in the server's player list (what the pause screen lists), in the game's map order; read on the
// game thread, the list is rewritten by its packet handler
[[nodiscard]] std::vector<PlayerEntry> player_list(LocalPlayer local_player, bool include_skins = false);

}
