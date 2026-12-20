#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <array>
#include <cstdint>
#include <span>

namespace bigtittes::engine::sdk::actor {

[[nodiscard]] LocalPlayer local_player();
void set_local_player(LocalPlayer player);
[[nodiscard]] ClientInstance local_client();
void set_local_client(ClientInstance client);
[[nodiscard]] ClientInstance client_of(LocalPlayer player);
[[nodiscard]] Level level_of(LocalPlayer player);
void note_local_knockback();
[[nodiscard]] std::uint32_t local_knockbacks();
void note_local_motion(std::span<const float, 3> motion);
[[nodiscard]] std::array<float, 3> last_local_motion();

}
