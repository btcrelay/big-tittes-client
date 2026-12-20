#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::impl::misplace {

// records a remote player's render position this frame and, with misplace set, pulls it toward `viewer` in place
void shift_toward_viewer(std::uintptr_t actor, float* position, const float* viewer);
// name tag listener: moves a tag drawn where a shifted player stood by that player's shift this frame
void shift_name_tag(std::uintptr_t tag);

}
