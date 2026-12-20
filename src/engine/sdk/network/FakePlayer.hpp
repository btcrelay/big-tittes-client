#pragma once

#include <array>
#include <cstdint>
#include <string_view>

namespace bigtittes::engine::sdk::network {

// a client-only player spawned through the game's own AddPlayer handling, with ids nothing else uses;
// position is the feet: the handler adds the eye height itself. call on the game thread
bool spawn_fake_player(std::string_view name, const std::array<float, 3>& feet, float pitch, float yaw);
void remove_fake_player();
// one of ours: visuals leave these out like any other entity the client made up
[[nodiscard]] bool is_fake_player(std::uint64_t runtime_id);

}
