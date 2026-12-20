#pragma once

#include <cstdint>

namespace bigtittes::engine::sdk::options {

// the game's Options, seen by the getGamma hook every frame
void note(std::uintptr_t options);

// the fov slider value in degrees, 60 (the game's default) until the options are known
[[nodiscard]] float field_of_view();
// writes the live fov value; the game picks it up on the next frame
void set_field_of_view(float degrees);
// the camera perspective option: 0 first person, 1 third person behind, 2 third person in front; -1 when unknown
[[nodiscard]] int perspective();
void set_perspective(int value);

}
