#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/killaura/Killaura.hpp"
#include "modules/combat/tpAura/TpAura.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "rendering/ui/Notification.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>

namespace bigtittes::engine::hook::impl::tp_aura {
namespace {

using client::feature::impl::combat::TpAura;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
// the reference's orbit: 1.25 blocks out, 0.28 rad further every 5 ms, 0.65 under the target's eye plus 0.1 a height
// step
constexpr double kOrbitRadius = 1.25;
constexpr double kOrbitStep = 0.28;
constexpr double kOrbitStepMs = 5.0;
constexpr double kBaseOffset = -0.65;
constexpr double kHeightStep = 0.1;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr auto kTick = std::chrono::milliseconds(50);

struct State {
    bool running = false;
    std::uint32_t target = 0;
    double orbit_angle = 0.0;
    Clock::time_point orbited_at{};
    Clock::time_point ticked_at{};
    Clock::time_point next_attack{};
};

State state;

TpAura* module() {
    return client::feature::Manager::instance().enabled<TpAura>();
}

std::mt19937& engine() {
    std::mt19937& generator = logic::random_engine();
    return generator;
}

// cps with up to one click either way, like the reference
double fluctuated_cps(int cps) {
    return std::clamp(cps + std::uniform_real_distribution<double>(-1.0, 1.0)(engine()), 1.0, 255.0);
}

// the locked target while the target filter still allows it, otherwise the nearest allowed target within reach
const targeting::Target* pick_target(const TpAura& aura, std::uintptr_t player, const float* eye,
                                     const std::array<targeting::Target, targeting::max_targets>& targets,
                                     std::size_t count) {
    const std::uint32_t self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    const targeting::Target* nearest = nullptr;
    double best = aura.distance() * aura.distance();
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self || targeting::is_friend(player, target.identifier) ||
            !targeting::allowed(player, target, aura.target_filter(), eye)) {
            continue;
        }
        if (target.identifier == state.target) {
            return &target;
        }
        const double dx = target.position[0] - eye[0];
        const double dy = target.position[1] - eye[1];
        const double dz = target.position[2] - eye[2];
        if (const double gap = dx * dx + dy * dy + dz * dz; gap <= best) {
            best = gap;
            nearest = &target;
        }
    }
    return nearest;
}

// moves us there for real, the way the game moves a player: the position, last tick's position (so nothing is drawn
// sliding back) and the box all shift together, and the motion stops
void place(sdk::Actor player, const double* eye) {
    const std::uintptr_t vector = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    const std::uintptr_t shape = sdk::entity::find_component(player, kShape, kShapeSize);
    float values[9]{};
    float box[6]{};
    if (!sdk::entity::read_floats(vector, values, 9) || !sdk::entity::read_floats(shape, box, 6)) {
        return;
    }
    for (int axis = 0; axis < 3; ++axis) {
        const float shift = static_cast<float>(eye[axis]) - values[axis];
        values[axis] += shift;
        values[axis + 3] += shift;
        box[axis] += shift;
        box[axis + 3] += shift;
    }
    values[6] = values[7] = values[8] = 0.0F;
    sdk::actor::clear_walk_input(player);
    sdk::entity::write_bytes(vector, values, sizeof(values));
    sdk::entity::write_bytes(shape, box, sizeof(box));
}

void stop() {
    silent_rotation::release(&state);
    state = State{};
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    TpAura* aura = module();
    if (aura == nullptr || player == 0) {
        if (state.running) {
            stop();
        }
        return;
    }
    if (!state.running) {
        state = State{};
        state.running = true;
        // the reference won't share the fight with KillAura
        auto* kill_aura = client::feature::Manager::instance().find<client::feature::impl::combat::Killaura>();
        if (kill_aura != nullptr && kill_aura->is_enabled()) {
            rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "TPAura",
                                              "You cannot use this while KillAura is enabled. Disable it first.", 3.0F);
            stop();
            aura->set_enabled(false);
            return;
        }
        state.orbited_at = Clock::now();
    }
    float eye[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize), eye, 3)) {
        return;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    // with the item limit on, holding anything else leaves us where we are
    const bool allowed_item = !aura->limit_to_items() || sdk::actor::held_matches(player_actor, aura->allowed_items());
    const targeting::Target* target = allowed_item ? pick_target(*aura, player, eye, targets, count) : nullptr;
    if (target == nullptr) {
        state.target = 0;
        silent_rotation::release(&state);
        return;
    }
    const float* center = target->position;
    const auto now = Clock::now();
    if (state.target != target->identifier) {
        state.target = target->identifier;
        state.orbit_angle = std::atan2(eye[2] - center[2], eye[0] - center[0]);
    }
    state.orbit_angle +=
        kOrbitStep * std::chrono::duration<double, std::milli>(now - state.orbited_at).count() / kOrbitStepMs;
    state.orbited_at = now;

    // a hit lands from where the server last saw us, the orbit point of the tick before, within reach of the target
    if (now >= state.next_attack) {
        if (const std::uintptr_t actor = sdk::actor::actor_of(player_actor, target->identifier).address(); actor != 0) {
            sdk::actor::attack(player_actor, sdk::Actor::from_address(actor), center);
            sdk::actor::swing(player_actor);
            state.next_attack = now +
                std::chrono::duration_cast<Clock::duration>(
                                    std::chrono::duration<double>(1.0 / fluctuated_cps(aura->cps())));
        }
    }

    const double destination[3]{center[0] + std::cos(state.orbit_angle) * kOrbitRadius,
                                center[1] + kBaseOffset + aura->height() * kHeightStep,
                                center[2] + std::sin(state.orbit_angle) * kOrbitRadius};
    // the server sees us looking at the middle of the target's body from the new spot; our own camera stays put
    const double look[3]{(target->low[0] + target->high[0]) * 0.5 - destination[0],
                         (target->low[1] + target->high[1]) * 0.5 - destination[1],
                         (target->low[2] + target->high[2]) * 0.5 - destination[2]};
    const float yaw = static_cast<float>(std::atan2(-look[0], look[2]) * kRadians);
    const float pitch = static_cast<float>(-std::atan2(look[1], std::hypot(look[0], look[2])) * kRadians);
    (void)silent_rotation::set(&state, yaw, pitch, false);
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        place(player_actor, destination);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    stop();
}

}

const Registration registration{install, nullptr, remove};

}
