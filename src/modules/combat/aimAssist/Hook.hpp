#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::impl::aim_assist {

// the entity AimAssist is aiming at this frame, 0 when it isn't aiming at anything
[[nodiscard]] std::uint32_t current_target();

}
