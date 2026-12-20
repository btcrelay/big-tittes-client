#pragma once

#include <imgui.h>

#include <string>
#include <string_view>

namespace bigtittes::rendering::ui::formatted {

// minecraft text with section-sign colour codes (§a, §r...), sized in pixels
[[nodiscard]] std::string strip(std::string_view text);
[[nodiscard]] float width(float size, std::string_view text);
// a code swaps the colour for the rest of the text, §r goes back to the base colour; other codes are dropped
void draw(ImDrawList* draw, float size, ImVec2 at, ImU32 base, std::string_view text, bool shadow = false);

// laid out like the game's own font: `pixel` screen pixels per font pixel, capitals 7 tall with their top on at.y,
// so offsets taken from the game's layout line up the same way
[[nodiscard]] float game_width(float pixel, std::string_view text);
void game_draw(ImDrawList* draw, float pixel, ImVec2 at, ImU32 base, std::string_view text, bool shadow = false);

}
