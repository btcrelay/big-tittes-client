#pragma once

#include "modules/movement/scaffold/Services.hpp"

#include <cstdint>

namespace bigtittes::engine::logic::scaffold {

void blatant_reset();
void blatant_frame(const sdk::actor::View& player);
[[nodiscard]] bool head_override(std::uintptr_t& actor, float& yaw, float& pitch);
void blatant_tick(const Scaffold& scaffold, const sdk::actor::View& player);

}
