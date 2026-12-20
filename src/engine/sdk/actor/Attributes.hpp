#pragma once

#include "engine/sdk/NativeRef.hpp"

#include <cstdint>
#include <optional>

namespace bigtittes::engine::sdk::actor {

enum class Attribute { health, absorption, hunger };

struct AttributeValue {
    float current = 0.0F;
    float max = 0.0F;
};

// an attribute of any actor through the game's own lookup; call on the game thread. servers keep other players'
// health to themselves, so for those it's whatever the client defaulted to
[[nodiscard]] std::optional<AttributeValue> attribute(Actor actor, Attribute which);

}
