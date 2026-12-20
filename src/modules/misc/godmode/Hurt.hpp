#pragma once

namespace bigtittes::engine::hook::impl::godmode {

// true while godmode is on, so the player's hurt override should report that nothing happened
[[nodiscard]] bool swallows_hurt();

}
