#pragma once

#include "modules/movement/scaffold/Services.hpp"

#include <array>

namespace bigtittes::engine::logic::scaffold {

[[nodiscard]] int cardinal_direction(float yaw);
[[nodiscard]] std::array<double, 3> offset_position(std::array<double, 3> position, int distance, int direction);
[[nodiscard]] bool placement_drifted(const std::array<double, 3>& placement, const std::array<double, 3>& player,
                                     int direction, double activation, int placed);
[[nodiscard]] float direction_rotation_speed(float yaw, int direction);

void god_bridge_enable();
void god_bridge_disable();
void god_bridge_frame(const sdk::actor::View& player);
void god_bridge_tick(const Scaffold& scaffold, const sdk::actor::View& player, float mouse_motion);

}
