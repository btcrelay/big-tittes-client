#pragma once

#include "engine/sdk/NativeRef.hpp"

namespace bigtittes::engine::hook::impl::local_player {

// game thread, once per turn update: the local player and its {pitch, yaw} delta in degrees (can be null)
using TurnListener = void (*)(sdk::LocalPlayer player, float* delta);

void listen_turn(TurnListener listener);
// the thread turn updates run on, the client's game thread; singleplayer runs the integrated server's loops on
// threads of their own, which must never touch client entities
[[nodiscard]] bool on_game_thread();

}
