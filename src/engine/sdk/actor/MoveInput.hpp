#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::actor {

inline constexpr std::uint32_t move_sneak = 0x200001;
inline constexpr std::uint32_t move_sneak_pressed = 0x800000;
inline constexpr std::uint32_t move_jump = 0x80;
inline constexpr std::uint32_t move_jump_pressed = 0x4000000;
inline constexpr std::uint32_t move_sprint = 0x100;
inline constexpr std::uint32_t move_forward = 0x2000;
inline constexpr std::uint32_t move_back = 0x4000;
inline constexpr std::uint32_t move_left = 0x8000;
inline constexpr std::uint32_t move_right = 0x10000;

[[nodiscard]] std::uintptr_t move_input_state(Actor player);
void set_move_input(std::uintptr_t state, std::uint32_t bits, bool down);
[[nodiscard]] std::uint32_t move_input(std::uintptr_t state);
// {left, forward} in [-1, 1] as the game sees it, touch joystick included; false where unknown
[[nodiscard]] bool move_vector(Actor player, float* out);
// move_vector, or {left, forward} rebuilt from the raw key bits where the vector isn't mapped
[[nodiscard]] bool move_direction(Actor player, float* out);
// Replace the current movement command, with the same axes as move_vector.
[[nodiscard]] bool set_move_direction(Actor player, float left, float forward);

}
