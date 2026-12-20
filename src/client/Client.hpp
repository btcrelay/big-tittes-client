#pragma once

namespace bigtittes::client {

void init(bool install_game_hooks = true);
void init_hooks();
void shutdown();
[[nodiscard]] bool is_initialized();
[[nodiscard]] bool are_hooks_initialized();

}
