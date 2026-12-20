#pragma once

#include <filesystem>

namespace bigtittes::platform::paths {

// folder holding the game's resource_packs (vanilla textures, ui json, blocks.json)
[[nodiscard]] std::filesystem::path game_data();
// BigTittes-owned user files, outside the game's resource packs and worlds.
[[nodiscard]] std::filesystem::path user_data();

}
