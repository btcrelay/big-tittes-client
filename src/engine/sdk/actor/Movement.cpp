#include "engine/sdk/actor/Movement.hpp"

#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"

#include <atomic>
#include <cmath>
#include <string>

namespace bigtittes::engine::sdk::actor {
namespace {

using entity::component::kShape;
using entity::component::kShapeSize;

constexpr std::uint32_t kGameType = entity::type_hash("ActorGameTypeComponent");
constexpr std::int32_t kCreative = 1;
constexpr std::uint32_t kFallDistance = entity::type_hash("FallDistanceComponent");

std::atomic_bool flying = false;

bool liquid_at(Actor player, float x, float y, float z) {
    const std::string name = world::block_name(world::block_at(
        LocalPlayer::from_address(player.address()), static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), static_cast<int>(std::floor(z))));
    return name.find("water") != std::string::npos || name.find("lava") != std::string::npos;
}

}

bool is_creative(Actor player) {
    std::int32_t type = -1;
    return player &&
        entity::read_bytes(entity::find_component(player, kGameType, sizeof(type)), &type, sizeof(type)) &&
        type == kCreative;
}

bool is_flying() {
    return flying.load(std::memory_order_relaxed);
}

void note_flying(bool value) {
    flying.store(value, std::memory_order_relaxed);
}

bool in_liquid(Actor player) {
    float box[6]{};
    if (!player || !entity::read_floats(entity::find_component(player, kShape, kShapeSize), box, 6)) {
        return false;
    }
    const float x = (box[0] + box[3]) * 0.5F;
    const float z = (box[2] + box[5]) * 0.5F;
    return liquid_at(player, x, box[1] + 0.1F, z) || liquid_at(player, x, box[1] + kEyeHeight, z);
}

float fall_distance(Actor actor) {
    float fall = 0.0F;
    (void)entity::read_floats(entity::find_component(actor, kFallDistance, sizeof(float)), &fall, 1);
    return fall;
}

void clear_walk_input(Actor player) {
    set_move_input(move_input_state(player), move_forward | move_back | move_left | move_right, false);
    if constexpr (layout::MoveInput::MoveVector != 0) {
        // the stick and the keys both end up in this {left, forward} pair, next to the raw bits
        if (const std::uintptr_t state = move_input_state(player)) {
            const float none[2]{};
            entity::write_bytes(state - layout::MoveInput::RawState + layout::MoveInput::MoveVector, none,
                                sizeof(none));
        }
    }
}

}
