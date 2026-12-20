#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/antiVoid/AntiVoid.hpp"
#include "modules/movement/fly/Fly.hpp"
#include "modules/movement/speed/Speed.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>

namespace bigtittes::engine::hook::impl::anti_void {
namespace {

using client::feature::impl::misc::AntiVoid;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
// the overworld floor; lower dimensions just find their bedrock first
constexpr int kWorldBottom = -64;
constexpr auto kLagbackTimeout = std::chrono::milliseconds(250);

// how far we've dropped since last standing, measured from the feet like a fall distance
bool airborne = false;
float fall_top = 0.0F;
// where the player last stood, as the position component holds it; the pull puts them back here
bool has_ground = false;
float ground_position[3]{};
bool lagback_pending = false;
Clock::time_point lagback_at{};

bool block_below(std::uintptr_t player, int x, int feet, int z) {
    for (int y = feet - 1; y >= kWorldBottom; --y) {
        if (sdk::world::solid_at(sdk::LocalPlayer::from_address(player), x, y, z)) {
            return true;
        }
    }
    return false;
}

void reset() {
    airborne = false;
    lagback_pending = false;
    lagback_at = Clock::now();
}

bool blocked(sdk::Actor player) {
    auto& manager = client::feature::Manager::instance();
    const auto* anti_void = manager.find<AntiVoid>();
    if (anti_void == nullptr || !anti_void->is_enabled()) {
        return true;
    }
    const auto* fly = manager.find<client::feature::impl::movement::Fly>();
    const auto* speed = manager.find<client::feature::impl::movement::Speed>();
    return sdk::actor::in_liquid(player) || sdk::actor::is_creative(player) || sdk::actor::is_flying() ||
        (fly != nullptr && fly->is_enabled()) || (anti_void->speed_check() && speed != nullptr && speed->is_enabled());
}

// each tick: over the void and fallen far enough, wait one tick, then put the player back where the fall started
void on_tick(std::uintptr_t) {
    const std::uintptr_t player = sdk::actor::local_player().address();
    const std::uintptr_t vector = sdk::entity::find_component(sdk::Actor::from_address(player), kStateVector, kStateVectorSize);
    const std::uintptr_t shape = sdk::entity::find_component(sdk::Actor::from_address(player), kShape, kShapeSize);
    float state[9]{};
    float box[6]{};
    if (player == 0 || vector == 0 || shape == 0 || !sdk::entity::read_floats(vector, state, 9) ||
        !sdk::entity::read_floats(shape, box, 6)) {
        return;
    }
    const bool on_ground = sdk::entity::has_component(sdk::Actor::from_address(player), kOnGround);
    // only while the block under the middle of the player holds them: at the very edge the game still says grounded
    // with the centre already over the void, and going back there would just drop them again
    if (on_ground &&
        sdk::world::solid_at(sdk::LocalPlayer::from_address(player), static_cast<int>(std::floor((box[0] + box[3]) * 0.5F)),
                             static_cast<int>(std::floor(box[1] - 0.01F)),
                             static_cast<int>(std::floor((box[2] + box[5]) * 0.5F)))) {
        std::copy(state, state + 3, ground_position);
        has_ground = true;
    }
    if (on_ground || state[7] >= 0.0F) {
        airborne = !on_ground;
        fall_top = box[1];
    } else if (!airborne) {
        airborne = true;
        fall_top = box[1];
    }
    if (blocked(sdk::Actor::from_address(player))) {
        lagback_pending = false;
        return;
    }
    const int x = static_cast<int>(std::floor((box[0] + box[3]) * 0.5F));
    const int z = static_cast<int>(std::floor((box[2] + box[5]) * 0.5F));
    const int feet = static_cast<int>(std::floor(box[1]));
    if (!lagback_pending && block_below(player, x, feet, z)) {
        return;
    }
    if ((lagback_pending && Clock::now() - lagback_at >= kLagbackTimeout) || on_ground) {
        reset();
        return;
    }
    auto* anti_void = client::feature::Manager::instance().find<AntiVoid>();
    const float fallen = airborne ? fall_top - box[1] : 0.0F;
    if (fallen < anti_void->fall_distance() || sdk::world::solid_at(sdk::LocalPlayer::from_address(player), x, feet - 1, z) || !has_ground) {
        return;
    }
    if (!lagback_pending) {
        lagback_pending = true;
        lagback_at = Clock::now();
        return;
    }
    // the reference only lifts the player and lets the server's lagback put them back on solid ground; nothing does
    // that on bedrock, so the pull itself goes back to the last spot stood on, standing still
    for (int axis = 0; axis < 3; ++axis) {
        const float shift = ground_position[axis] - state[axis];
        state[axis] += shift;
        state[axis + 3] += shift;
        box[axis] += shift;
        box[axis + 3] += shift;
    }
    state[6] = state[7] = state[8] = 0.0F;
    sdk::actor::clear_walk_input(sdk::Actor::from_address(player));
    sdk::entity::write_bytes(vector, state, sizeof(state));
    sdk::entity::write_bytes(shape, box, sizeof(box));
}

// a server correction ends the attempt
bool on_receive(int id, std::uintptr_t packet) {
    if ((id == packet_receive::move_player && packet_receive::targets_local(packet)) ||
        id == packet_receive::correct_player_move_prediction) {
        reset();
    }
    return false;
}

void install() {
    auth_input::listen_write(&on_tick);
    packet_receive::listen_receive(&on_receive);
}

}

const Registration registration{install, nullptr, nullptr};

}
