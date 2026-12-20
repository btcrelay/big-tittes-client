#pragma once

#include <cstdint>

namespace bigtittes::engine::hook::impl::game_mode {

// game thread, at GameMode::attack before the hit is sent
using AttackListener = void (*)(std::uintptr_t game_mode, std::uintptr_t target);
// false drops the attack before the game makes it; attacks BigTittes makes itself never reach filters
using AttackFilter = bool (*)(std::uintptr_t game_mode, std::uintptr_t target);

void listen_attack(AttackListener listener);
void filter_attack(AttackFilter filter);

}
