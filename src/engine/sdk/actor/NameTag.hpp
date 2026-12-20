#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>
#include <string>

namespace bigtittes::engine::sdk::actor {

[[nodiscard]] Actor actor_of(Actor any_actor, std::uint32_t identifier);
[[nodiscard]] std::string name_tag(Actor actor);

}
