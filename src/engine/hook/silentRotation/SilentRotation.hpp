#pragma once

namespace bigtittes::engine::hook::impl::silent_rotation {

// the rotation the server gets instead of the view until released; the camera and the player's own view never move.
// one owner at a time, false while someone else holds it. correct_movement keeps the walk where the real view points
bool set(const void* owner, float yaw, float pitch, bool correct_movement);
void release(const void* owner);
[[nodiscard]] bool held_by_other(const void* owner);
// the rotation the last PlayerAuthInput carried, silent or not: an attack sent now is judged against it, since the
// next packet with the new aim only leaves at the end of the tick. false before any packet went out
[[nodiscard]] bool last_sent(float& yaw, float& pitch);

}
