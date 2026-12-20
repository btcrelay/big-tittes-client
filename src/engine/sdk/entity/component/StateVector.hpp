#pragma once

#include "engine/sdk/world/vectors/Vec3.hpp"

namespace bigtittes::engine::sdk::entity::component {

struct StateVector {
    world::Vec3 position;
    world::Vec3 previous_position;
    world::Vec3 velocity;
};

static_assert(sizeof(StateVector) == 0x24);

}
