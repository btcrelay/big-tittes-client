#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <array>
#include <cstddef>
#include <cstdint>

namespace bigtittes::engine::sdk::actor {

struct Seen {
    Actor actor;
    float x = 0.0F;
    float y = 0.0F;
    float z = 0.0F;
    float shift_x = 0.0F;
    float shift_z = 0.0F;
};

inline constexpr std::size_t max_seen_players = 32;

void begin_seen_frame();
void record_seen_player(const Seen& player);
[[nodiscard]] std::size_t seen_players(std::array<Seen, max_seen_players>& out);
// the player drawn this frame at that spot (before any misplace shift), empty for none
[[nodiscard]] Actor actor_at(float x, float z, float tolerance);
[[nodiscard]] bool shift_at(float x, float z, float tolerance, float& shift_x, float& shift_z);

}
