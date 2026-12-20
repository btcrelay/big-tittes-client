#pragma once

namespace bigtittes::rendering {

void init();
void shutdown();
[[nodiscard]] bool is_ready();
[[nodiscard]] bool is_menu_visible();
void set_menu_visible(bool visible);
[[nodiscard]] bool is_game_cursor_locked();
[[nodiscard]] bool is_hud_hidden();
// keeps the game from seeing mouse clicks and touches, for work done in a screen that isn't drawn
void set_game_input_held(bool held);

}
