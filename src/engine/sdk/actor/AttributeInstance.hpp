#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>

namespace bigtittes::engine::sdk::actor {

// Actor::getMutableAttribute through `get`: the AttributeInstance for `definition`, 0 when the actor has none.
// windows hands the handle back through an out pointer, arm64 in x0/x1, so the call itself is per platform
[[nodiscard]] std::uintptr_t attribute_instance(void* get, Actor actor, void* definition);

}
