#pragma once

#include <string>
#include <string_view>

namespace bigtittes::rendering::ui::game_icons {

[[nodiscard]] std::string resolve(std::string_view atlas, std::string_view key, int frame);
[[nodiscard]] std::string resolve_block(std::string_view block, int aux);
// an icon straight from a pack texture path, like "textures/items/diamond_sword"
[[nodiscard]] std::string resolve_path(std::string_view path);
// a mob effect's icon from the game's own packs ("speed" -> its speed_effect texture), empty when the game has none
[[nodiscard]] std::string resolve_effect(std::string_view effect);

}
