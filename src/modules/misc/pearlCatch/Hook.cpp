#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/pearlCatch/PearlCatch.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/rotation/Turn.hpp"
#include "engine/math/Angle.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Notification.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <string_view>

namespace bigtittes::engine::hook::impl::pearl_catch {
namespace {

using client::feature::impl::misc::PearlCatch;
using Clock = std::chrono::steady_clock;

using sdk::entity::component::kStateVector;
using sdk::entity::component::kStateVectorSize;
// both projectiles leave at 1.5 blocks a tick; the pearl slows by 0.99 and falls 0.03 a tick, the charge flies straight
constexpr double kProjectileSpeed = 1.5;
constexpr double kPearlDrag = 0.99;
constexpr double kPearlGravity = 0.03;
constexpr double kMaxInterceptDistanceSquared = 0.36;
constexpr int kMaxFlightTicks = 30;
constexpr int kMaxAimTicks = 40;
using sdk::actor::kHotbarSlots;
// bedrock ignores a second use this soon after the first (fastplace's 4 tick game delay), so the charge never goes
// out sooner than this after the pearl
constexpr int kUseInterval = 4;
constexpr float kTolerance = 0.35F;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr auto kTick = std::chrono::milliseconds(50);

enum class Phase { idle, aiming_pearl, throwing_pearl, aiming_charge, waiting_for_charge, finished };

struct Plan {
    float pearl_yaw = 0.0F;
    float pearl_pitch = 0.0F;
    float charge_yaw = 0.0F;
    float charge_pitch = 0.0F;
    int charge_tick = 0;
    double miss_distance_squared = 0.0;
    bool absolute_charge_timing = false;
};

struct State {
    bool running = false;
    Phase phase = Phase::idle;
    std::optional<Plan> plan;
    std::optional<rotation::Turn> turn;
    int pearl_slot = -1;
    int charge_slot = -1;
    int saved_slot = -1;
    int phase_ticks = 0;
    int ticks_since_pearl = 0;
    const char* failure = nullptr;
    bool use_down = false;
    Clock::time_point ticked_at{};
};

std::mutex state_mutex;
State state;

PearlCatch* module() {
    return client::feature::Manager::instance().enabled<PearlCatch>();
}

struct Body {
    double eye[3]{};
    double motion[3]{};
    float yaw = 0.0F;
    float pitch = 0.0F;
};

bool read_body(sdk::Actor player, const sdk::actor::View& view, Body& out) {
    float eye[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), eye, 3)) {
        return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
        out.eye[axis] = eye[axis];
        out.motion[axis] = view.motion[axis];
    }
    if (view.on_ground) {
        out.motion[1] = 0.0;
    }
    out.yaw = view.yaw;
    out.pitch = view.pitch;
    return true;
}

void direction(float yaw, float pitch, double* out) {
    const double yaw_radians = yaw / kRadians;
    const double pitch_radians = pitch / kRadians;
    out[0] = -std::sin(yaw_radians) * std::cos(pitch_radians);
    out[1] = -std::sin(pitch_radians);
    out[2] = std::cos(yaw_radians) * std::cos(pitch_radians);
}

// the pearl from now and the charge from `charge_tick` on, both carried by the player's motion: how close they get
std::optional<Plan> evaluate_plan(const Body& body, float pearl_yaw, float pearl_pitch, float charge_yaw,
                                  float charge_pitch, int charge_tick, int minimum_delay, bool absolute_charge_timing) {
    if (charge_tick < minimum_delay) {
        return std::nullopt;
    }
    double pearl_direction[3]{};
    double charge_direction[3]{};
    direction(pearl_yaw, pearl_pitch, pearl_direction);
    direction(charge_yaw, charge_pitch, charge_direction);
    double pearl[3]{body.eye[0], body.eye[1] - 0.1, body.eye[2]};
    double pearl_motion[3]{};
    double charge[3]{};
    double charge_motion[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        pearl_motion[axis] = pearl_direction[axis] * kProjectileSpeed + body.motion[axis];
        charge[axis] = body.eye[axis] + body.motion[axis] * charge_tick;
        charge_motion[axis] = charge_direction[axis] * kProjectileSpeed + body.motion[axis];
    }
    double closest = std::numeric_limits<double>::max();
    double previous_gap[3]{};
    for (int tick = 1; tick <= charge_tick + kMaxFlightTicks; ++tick) {
        pearl_motion[0] *= kPearlDrag;
        pearl_motion[1] = (pearl_motion[1] - kPearlGravity) * kPearlDrag;
        pearl_motion[2] *= kPearlDrag;
        for (int axis = 0; axis < 3; ++axis) {
            pearl[axis] += pearl_motion[axis];
        }
        if (tick <= charge_tick) {
            continue;
        }
        double gap[3]{};
        double projection = 0.0;
        double length_squared = 0.0;
        for (int axis = 0; axis < 3; ++axis) {
            charge[axis] += charge_motion[axis];
            gap[axis] = pearl[axis] - charge[axis];
            const double move = gap[axis] - previous_gap[axis];
            projection += previous_gap[axis] * move;
            length_squared += move * move;
        }
        double distance = 0.0;
        if (tick > charge_tick + 1 && length_squared > 1e-8) {
            const double fraction = std::clamp(-projection / length_squared, 0.0, 1.0);
            for (int axis = 0; axis < 3; ++axis) {
                const double nearest = std::lerp(previous_gap[axis], gap[axis], fraction);
                distance += nearest * nearest;
            }
        } else {
            for (double axis : gap) distance += axis * axis;
        }
        std::copy(std::begin(gap), std::end(gap), previous_gap);
        closest = std::min(closest, distance);
    }
    if (closest > kMaxInterceptDistanceSquared) {
        return std::nullopt;
    }
    return Plan{pearl_yaw, pearl_pitch, charge_yaw, charge_pitch, charge_tick, closest, absolute_charge_timing};
}

// the pearl goes nearly straight up (also along the walk when it differs from the view), the charge right after it
std::optional<Plan> find_upward_plan(const Body& body, int minimum_delay) {
    const float reference_yaw = body.yaw;
    float pearl_yaws[2]{reference_yaw, reference_yaw};
    int yaw_count = 1;
    if (body.motion[0] * body.motion[0] + body.motion[2] * body.motion[2] >= 0.003) {
        const float movement_yaw = static_cast<float>(std::atan2(-body.motion[0], body.motion[2]) * kRadians);
        if (std::abs(logic::wrap_degrees(movement_yaw - reference_yaw)) >= 20.0F) {
            pearl_yaws[1] = movement_yaw;
            yaw_count = 2;
        }
    }
    std::optional<Plan> best;
    double best_score = std::numeric_limits<double>::max();
    for (float pearl_pitch = -90.0F; pearl_pitch <= -76.0F; pearl_pitch += 0.5F) {
        for (int base = 0; base < yaw_count; ++base) {
            for (float pearl_yaw_offset = -20.0F; pearl_yaw_offset <= 20.0F; pearl_yaw_offset += 2.5F) {
                const float pearl_yaw = pearl_yaws[base] + pearl_yaw_offset;
                for (float charge_pitch = -90.0F; charge_pitch <= -86.0F; charge_pitch += 1.0F) {
                    for (float charge_yaw_offset = -20.0F; charge_yaw_offset <= 20.0F; charge_yaw_offset += 5.0F) {
                        const float charge_yaw = reference_yaw + charge_yaw_offset;
                        const auto candidate = evaluate_plan(body, pearl_yaw, pearl_pitch, charge_yaw, charge_pitch,
                                                             minimum_delay, minimum_delay, true);
                        if (!candidate) {
                            continue;
                        }
                        const double score = candidate->miss_distance_squared +
                            std::abs(logic::wrap_degrees(charge_yaw - reference_yaw)) * 0.01 +
                            std::abs(logic::wrap_degrees(pearl_yaw - reference_yaw)) * 0.003 +
                            std::abs(charge_pitch + 90.0F) * 0.03;
                        if (score < best_score) {
                            best = candidate;
                            best_score = score;
                        }
                    }
                }
            }
        }
    }
    return best;
}

// the charge goes where you look; the pearl is thrown anywhere it will cross that line in time
std::optional<Plan> find_current_aim_plan(const Body& body, int minimum_delay) {
    const float charge_yaw = body.yaw;
    const float charge_pitch = body.pitch;
    std::optional<Plan> best;
    double best_score = std::numeric_limits<double>::max();
    const int first_delay = std::max(3, minimum_delay);
    for (int delay = first_delay; delay <= first_delay + 12; ++delay) {
        for (float pitch = -90.0F; pitch <= 60.0F; pitch += 2.5F) {
            for (float yaw_offset = -180.0F; yaw_offset < 180.0F; yaw_offset += 5.0F) {
                const float pearl_yaw = charge_yaw + yaw_offset;
                const auto candidate =
                    evaluate_plan(body, pearl_yaw, pitch, charge_yaw, charge_pitch, delay, delay, true);
                if (!candidate) {
                    continue;
                }
                const double score = candidate->miss_distance_squared +
                    std::abs(logic::wrap_degrees(pearl_yaw - charge_yaw)) * 0.0005 + delay * 0.0001;
                if (score < best_score) {
                    best = candidate;
                    best_score = score;
                }
            }
        }
    }
    return best;
}

int find_hotbar_slot(sdk::Actor player, std::string_view name) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(player, slot, item) && item.name == name) {
            return slot;
        }
    }
    return -1;
}

void set_rotation(const PearlCatch& catcher, const sdk::actor::View& view, float yaw, float pitch) {
    rotation::Turn turn = state.turn && state.turn->silent == catcher.silent_aim()
        ? *state.turn
        : rotation::start(view, catcher.silent_aim());
    turn.target_yaw = yaw;
    turn.target_pitch = pitch;
    turn.speed = catcher.aim_speed();
    turn.tolerance = kTolerance;
    turn.scale_axes = true;
    turn.acceleration = rotation::Acceleration::linear;
    turn.clamp_to_remaining = true;
    turn.complete = false;
    state.turn = turn;
}

void release_rotation() {
    state.turn.reset();
    silent_rotation::release(&state);
}

bool has_rotation_control() {
    return state.turn && (!state.turn->silent || !silent_rotation::held_by_other(&state));
}

bool rotation_ready(const sdk::actor::View& view) {
    return has_rotation_control() && rotation::done(*state.turn, view);
}

void step_rotation(const sdk::actor::View& view, float* delta) {
    if (has_rotation_control()) {
        rotation::step(*state.turn, view, delta, &state);
    }
}

// the item goes in hand a tick before its throw: a use pressed in the same instant as the slot change still lands on
// the old item, which threw a second (cooled down) pearl instead of the charge
void hold_slot(sdk::Actor player, int slot) {
    if (sdk::actor::selected_slot(player) != slot) {
        sdk::actor::select_slot(player, slot);
    }
}

// tap use with the item already in hand, the throw a right click makes; the press goes back up next tick.
// false when the slot still had to be selected, the throw then waits a tick
bool throw_from_slot(sdk::Actor player, int slot) {
    if (sdk::actor::selected_slot(player) != slot) {
        sdk::actor::select_slot(player, slot);
        return false;
    }
    platform::input::send(platform::input::Action::use, true);
    state.use_down = true;
    return true;
}

void release_use() {
    if (state.use_down) {
        platform::input::send(platform::input::Action::use, false);
        state.use_down = false;
    }
}

void finish(sdk::Actor player) {
    release_rotation();
    release_use();
    if (player && state.saved_slot != -1) {
        sdk::actor::select_slot(player, state.saved_slot);
    }
    state = State{};
}

// enabling plans both throws from where the player is now; no pearl, no charge or no plan turns it straight back off
bool start(const PearlCatch& catcher, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    Body body;
    if (!read_body(player_ref, view, body)) {
        state.failure = "Could not read the throw position";
        return false;
    }
    state.pearl_slot = find_hotbar_slot(player_ref, "ender_pearl");
    state.charge_slot = find_hotbar_slot(player_ref, "wind_charge");
    if (state.pearl_slot == -1 || state.charge_slot == -1) {
        state.failure = state.pearl_slot == -1 ? "No ender pearl in the hotbar" : "No wind charge in the hotbar";
        return false;
    }
    state.saved_slot = sdk::actor::selected_slot(player_ref);
    const int configured_delay = catcher.charge_delay();
    state.plan = catcher.current_aim() ? find_current_aim_plan(body, std::max(kUseInterval, configured_delay))
                                       : find_upward_plan(body, std::max(kUseInterval, configured_delay));
    if (!state.plan) {
        state.failure = "The two trajectories could not meet from this position";
        return false;
    }
    state.phase = Phase::aiming_pearl;
    state.phase_ticks = 0;
    state.ticks_since_pearl = 0;
    set_rotation(catcher, view, state.plan->pearl_yaw, state.plan->pearl_pitch);
    return true;
}

// false once the run is over and the module should switch off
bool game_tick(const PearlCatch& catcher, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    const bool released = state.use_down;
    release_use();
    ++state.phase_ticks;
    if (state.phase == Phase::aiming_charge || state.phase == Phase::waiting_for_charge) {
        ++state.ticks_since_pearl;
    }
    if (state.phase_ticks > kMaxAimTicks && state.phase != Phase::waiting_for_charge) {
        state.failure = "Could not line up the throw in time";
        return false;
    }
    if (state.phase != Phase::finished) {
        const bool throwing_charge = state.phase == Phase::aiming_charge || state.phase == Phase::waiting_for_charge;
        sdk::actor::HeldItem held;
        if (!sdk::actor::hotbar_item(player_ref, throwing_charge ? state.charge_slot : state.pearl_slot, held) ||
            held.name != (throwing_charge ? "wind_charge" : "ender_pearl") || held.count <= 0) {
            state.failure = "The planned item is no longer in its hotbar slot";
            return false;
        }
    }
    const Plan& plan = *state.plan;
    switch (state.phase) {
    case Phase::aiming_pearl:
        hold_slot(player_ref, state.pearl_slot);
        if (rotation_ready(view)) {
            state.phase = Phase::throwing_pearl;
        }
        break;
    case Phase::throwing_pearl:
        if (!throw_from_slot(player_ref, state.pearl_slot)) {
            break;
        }
        state.phase = Phase::aiming_charge;
        state.phase_ticks = 0;
        state.ticks_since_pearl = 0;
        set_rotation(catcher, view, plan.charge_yaw, plan.charge_pitch);
        break;
    case Phase::aiming_charge:
        hold_slot(player_ref, state.charge_slot);
        if (!has_rotation_control()) {
            break;
        }
        if (rotation_ready(view)) {
            state.phase = Phase::waiting_for_charge;
            state.phase_ticks = 0;
        } else if (plan.absolute_charge_timing && state.ticks_since_pearl >= plan.charge_tick) {
            state.failure = "The wind charge aim missed the intercept window";
            return false;
        }
        break;
    case Phase::waiting_for_charge:
        if ((plan.absolute_charge_timing ? state.ticks_since_pearl >= plan.charge_tick
                                         : state.phase_ticks >= plan.charge_tick) &&
            state.ticks_since_pearl >= kUseInterval) {
            if (throw_from_slot(player_ref, state.charge_slot)) {
                state.phase = Phase::finished;
            }
        }
        break;
    case Phase::finished:
        // the charge's press only just went back up: the slot stays on it one more tick
        if (released) {
            break;
        }
        return false;
    case Phase::idle:
        break;
    }
    return true;
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    PearlCatch* catcher = module();
    std::lock_guard lock(state_mutex);
    if (catcher == nullptr || player == 0) {
        if (state.running) {
            finish(player_actor);
        }
        return;
    }
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        if (state.running) {
            finish(player_actor);
            catcher->set_enabled(false);
        }
        return;
    }
    const auto notify_failure = [&] {
        if (catcher->notifications() && state.failure != nullptr) {
            rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "PearlCatch", state.failure);
        }
    };
    sdk::actor::View view;
    if (!sdk::actor::read_view(player_actor, view)) {
        return;
    }
    if (!state.running) {
        state.running = true;
        state.ticked_at = Clock::now();
        if (!start(*catcher, player, view)) {
            notify_failure();
            finish(player_actor);
            catcher->set_enabled(false);
            return;
        }
    }
    const auto now = Clock::now();
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        if (!game_tick(*catcher, player, view)) {
            notify_failure();
            finish(player_actor);
            catcher->set_enabled(false);
            return;
        }
    }
    step_rotation(view, delta);
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    release_rotation();
    release_use();
    state = State{};
}

}

const Registration registration{install, nullptr, remove};

}
