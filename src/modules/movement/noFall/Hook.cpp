#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/movement/noFall/NoFall.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>

namespace bigtittes::engine::hook::impl::no_fall {
namespace {

using client::feature::impl::movement::NoFall;

constexpr std::uint32_t kFallDistance = sdk::entity::type_hash("FallDistanceComponent");
using sdk::entity::component::kStateVector;
using sdk::entity::component::kStateVectorSize;
constexpr float kNormalFall = 2.224F;
// AntiCheat: past this fall distance every other falling tick reports the previous tick's height (plus a lift) with no
// motion, so the server keeps resetting the fall instead of adding it up
constexpr float kMinimumDistance = 2.8F;
constexpr float kMaximumDownward = -0.001F;
constexpr float kLift = 0.1F;

bool active = false;
float ground_y = 0.0F;

// what the server can know: built from the auth input we actually send, after our own edits, never from components
constexpr std::uint64_t kJumping = 1ULL << 6;
constexpr std::uint64_t kVerticalCollision = 1ULL << 50;

struct Sent {
    std::uintptr_t player = 0;
    bool known = false;
    float y = 0.0F;
    bool airborne = false;
    float last_delta_y = 0.0F;
    double fall = 0.0;
    bool on_ground = false;
};
Sent sent;

void track(std::uintptr_t packet) {
    // a new world starts from scratch, the first packet there is no fall
    if (const std::uintptr_t player = sdk::actor::local_player().address(); player != sent.player) {
        sent = {};
        sent.player = player;
    }
    float position[3]{};
    float delta[3]{};
    std::uint64_t input = 0;
    if (!sdk::entity::read_floats(packet + auth_input::position, position, 3) ||
        !sdk::entity::read_floats(packet + auth_input::delta, delta, 3) ||
        !sdk::entity::read_bytes(packet + auth_input::input_data, &input, sizeof(input))) {
        return;
    }
    const double delta_y = sent.known ? static_cast<double>(position[1]) - sent.y : 0.0;
    const double input_delta_y = delta[1];
    const double fall_step = std::max(0.0, std::max(-delta_y, -input_delta_y));
    const bool collided = (input & kVerticalCollision) != 0;
    const bool landed = collided ||
        (sent.airborne && sent.last_delta_y < -0.001F && std::abs(delta_y) < 0.02 && std::abs(input_delta_y) < 0.02);
    const bool supporting = !sent.airborne && std::abs(delta_y) < 0.02 && std::abs(input_delta_y) < 0.02;
    if (landed || supporting) {
        sent.fall = 0.0;
        sent.airborne = false;
    } else if (delta_y > 0.001 || input_delta_y > 0.001) {
        sent.airborne = true;
        sent.fall = 0.0;
    } else if (fall_step > 0.0) {
        sent.airborne = true;
        sent.fall += fall_step;
    }
    sent.last_delta_y = delta[1];
    sent.y = position[1];
    sent.known = true;
    sent.on_ground = (input & kJumping) == 0 && collided && delta[1] <= 0.0F;
}

bool is_air(const std::string& name) {
    return name == "minecraft:air" || name == "tile.air" || name == "air";
}

bool anti_cheat(std::uintptr_t player, std::uintptr_t packet) {
    float position[3]{};
    float delta[3]{};
    if (!sdk::entity::read_floats(packet + auth_input::position, position, 3) ||
        !sdk::entity::read_floats(packet + auth_input::delta, delta, 3)) {
        return false;
    }
    if (sent.on_ground || sent.fall < kMinimumDistance || delta[1] >= kMaximumDownward) {
        active = false;
        return false;
    }
    const bool was_active = active;
    active = !was_active;
    if (!was_active) {
        ground_y = position[1];
        return false;
    }
    // truncating casts on purpose, the block test is the same rough probe either way
    const std::uintptr_t block = sdk::world::block_at(sdk::LocalPlayer::from_address(player), static_cast<int>(position[0]),
                                                      static_cast<int>(ground_y) + 1, static_cast<int>(position[2]));
    if (block == 0 || !is_air(sdk::world::block_name(block))) {
        return false;
    }
    position[1] = ground_y + kLift;
    const float still[3]{};
    sdk::entity::write_bytes(packet + auth_input::position, position, sizeof(position));
    sdk::entity::write_bytes(packet + auth_input::delta, still, sizeof(still));
    return true;
}

// bedrock's auth input carries no onGround flag, the server works fall distance out from movement. Normal clears the
// fall distance we track (what the ground flag did for the server); AntiCheat rewrites the auth input itself
void on_write(std::uintptr_t packet) {
    auto* nofall = client::feature::Manager::instance().find<NoFall>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (nofall == nullptr || !nofall->is_enabled() || player == 0) {
        active = false;
        track(packet);
        return;
    }
    if (nofall->anti_cheat()) {
        anti_cheat(player, packet);
        track(packet);
        return;
    }
    track(packet);
    const std::uintptr_t distance = sdk::entity::find_component(sdk::Actor::from_address(player), kFallDistance, sizeof(float));
    float fall = 0.0F;
    if (distance == 0 || !sdk::entity::read_floats(distance, &fall, 1)) {
        return;
    }
    float state[9]{};
    if (fall > kNormalFall &&
        sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(player), kStateVector, kStateVectorSize), state, 9) &&
        state[7] < 0.0F) {
        const float none = 0.0F;
        sdk::entity::write_bytes(distance, &none, sizeof(none));
    }
}

void install() {
    auth_input::listen_write(&on_write);
}

}

const Registration registration{install, nullptr, nullptr};

}
