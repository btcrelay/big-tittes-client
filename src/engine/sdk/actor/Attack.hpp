#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::actor {

// GameMode::attack on our own behalf; attack filters let these through (killaura, antifireball, hitswap's follow-up)
bool attack(Actor player, Actor target, const float* position);
// the arm swing a real click plays, the attack call alone doesn't animate
void swing(Actor player);
// true while one of our own attacks is running on this thread
[[nodiscard]] bool attacking_directly();

}
