#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::actor {

// game type creative (1 in the actor's game type)
[[nodiscard]] bool is_creative(Actor player);
// flying with the creative/ability flight, as our own movement packets last reported it
[[nodiscard]] bool is_flying();
void note_flying(bool flying);
// feet or eyes inside water or lava
[[nodiscard]] bool in_liquid(Actor player);
// blocks fallen since last on the ground, 0 when unreadable
[[nodiscard]] float fall_distance(Actor actor);
// drops this tick's walking input (WASD and the stick), jump and sneak stay
void clear_walk_input(Actor player);

}
