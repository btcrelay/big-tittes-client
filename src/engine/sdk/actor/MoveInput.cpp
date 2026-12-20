#include "engine/sdk/actor/MoveInput.hpp"

#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/Layout.hpp"

#include <cmath>

namespace bigtittes::engine::sdk::actor {
namespace {

constexpr std::uint32_t kMoveInput = entity::type_hash("MoveInputComponent");
constexpr std::size_t kMoveInputSize = layout::MoveInput::MoveInputSize;
constexpr std::uintptr_t kRawState = layout::MoveInput::RawState;

}

std::uintptr_t move_input_state(Actor player) {
    const std::uintptr_t component = !player ? 0 : entity::find_component(player, kMoveInput, kMoveInputSize);
    return component == 0 ? 0 : component + kRawState;
}

std::uint32_t move_input(std::uintptr_t state) {
    std::uint32_t raw = 0;
    if (state != 0) {
        entity::read_bytes(state, &raw, sizeof(raw));
    }
    return raw;
}

void set_move_input(std::uintptr_t state, std::uint32_t bits, bool down) {
    std::uint32_t raw = 0;
    if (state == 0 || !entity::read_bytes(state, &raw, sizeof(raw))) {
        return;
    }
    const std::uint32_t wanted = down ? raw | bits : raw & ~bits;
    if (wanted != raw) {
        entity::write_bytes(state, &wanted, sizeof(wanted));
    }
}

bool move_vector(Actor player, float* out) {
    if constexpr (layout::MoveInput::MoveVector == 0) {
        return false;
    }
    const std::uintptr_t component = !player ? 0 : entity::find_component(player, kMoveInput, kMoveInputSize);
    return component != 0 && entity::read_floats(component + layout::MoveInput::MoveVector, out, 2);
}

bool move_direction(Actor player, float* out) {
    if (move_vector(player, out)) {
        return true;
    }
    const std::uintptr_t state = move_input_state(player);
    if (state == 0) {
        return false;
    }
    const std::uint32_t raw = move_input(state);
    out[0] = ((raw & move_left) != 0 ? 1.0F : 0.0F) - ((raw & move_right) != 0 ? 1.0F : 0.0F);
    out[1] = ((raw & move_forward) != 0 ? 1.0F : 0.0F) - ((raw & move_back) != 0 ? 1.0F : 0.0F);
    return true;
}

bool set_move_direction(Actor player, float left, float forward) {
    const auto state = move_input_state(player);
    const float length = std::hypot(left, forward);
    if (state == 0 || length < 1e-4F || !std::isfinite(length)) {
        return false;
    }
    if constexpr (layout::MoveInput::MoveVector != 0) {
        const float input[2]{left / length, forward / length};
        if (!entity::write_bytes(state - kRawState + layout::MoveInput::MoveVector, input, sizeof(input))) {
            return false;
        }
    }
    constexpr float cardinal_threshold = 0.2F;
    std::uint32_t directions = 0;
    if (std::abs(left / length) >= cardinal_threshold) directions |= left > 0 ? move_left : move_right;
    if (std::abs(forward / length) >= cardinal_threshold) directions |= forward > 0 ? move_forward : move_back;
    constexpr auto mask = move_left | move_right | move_forward | move_back;
    set_move_input(state, mask & ~directions, false);
    set_move_input(state, directions, true);
    return true;
}

}
