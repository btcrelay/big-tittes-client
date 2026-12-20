#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/windCharge/WindCharge.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/rotation/Turn.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/View.hpp"
#include "platform/Input.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>

namespace bigtittes::engine::hook::impl::wind_charge {
namespace {

using client::feature::impl::misc::WindCharge;
using Clock = std::chrono::steady_clock;

using sdk::actor::kHotbarSlots;
constexpr float kDownPitch = 90.0F;
constexpr float kTolerance = 5.0F;
// far enough down for the charge to hit the ground under you even mid turn
constexpr float kThrowPitch = 80.0F;
constexpr auto kTick = std::chrono::milliseconds(50);

enum class Phase { select, aim, jump, done };

struct State {
    bool running = false;
    Phase phase = Phase::select;
    int saved_slot = -1;
    bool use_down = false;
    bool jump_down = false;
    std::optional<rotation::Turn> turn;
    Clock::time_point ticked_at{};
};

std::mutex state_mutex;
State state;

WindCharge* module() {
    return client::feature::Manager::instance().enabled<WindCharge>();
}

int find_wind_charge_slot(sdk::Actor player) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(player, slot, item) && item.name == "wind_charge") {
            return slot;
        }
    }
    return -1;
}

void press_jump(sdk::Actor player, bool down) {
    sdk::actor::set_move_input(sdk::actor::move_input_state(player),
                               down ? sdk::actor::move_jump | sdk::actor::move_jump_pressed : sdk::actor::move_jump,
                               down);
    state.jump_down = down;
}

void release_inputs(std::uintptr_t player) {
    if (state.use_down) {
        platform::input::send(platform::input::Action::use, false);
        state.use_down = false;
    }
    if (state.jump_down && player != 0) {
        press_jump(sdk::Actor::from_address(player), false);
    }
}

void finish(std::uintptr_t player) {
    release_inputs(player);
    state.turn.reset();
    silent_rotation::release(&state);
    if (player != 0 && state.saved_slot != -1) {
        sdk::actor::select_slot(sdk::Actor::from_address(player), state.saved_slot);
    }
    state = State{};
}

// false once the run is over: turn down, throw the charge at your feet, jump with it
bool game_tick(const WindCharge& charge, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (state.use_down) {
        platform::input::send(platform::input::Action::use, false);
        state.use_down = false;
    }
    switch (state.phase) {
    case Phase::select: {
        const int slot = find_wind_charge_slot(player_ref);
        if (slot == -1 || !view.on_ground) {
            break;
        }
        sdk::actor::select_slot(player_ref, slot);
        if (charge.silent_aim() && silent_rotation::held_by_other(&state)) {
            break;
        }
        rotation::Turn turn = rotation::start(view, charge.silent_aim());
        turn.has_yaw = false;
        turn.target_pitch = kDownPitch;
        turn.speed = std::floor(charge.aim_speed());
        turn.tolerance = kTolerance;
        turn.acceleration = rotation::Acceleration::linear;
        state.turn = turn;
        state.phase = Phase::aim;
        break;
    }
    case Phase::aim: {
        if (!state.turn) {
            return false;
        }
        float yaw = 0.0F;
        float pitch = 0.0F;
        rotation::look(*state.turn, view, yaw, pitch);
        if (rotation::done(*state.turn, view) || pitch > kThrowPitch) {
            platform::input::send(platform::input::Action::use, true);
            state.use_down = true;
            state.phase = Phase::jump;
        }
        break;
    }
    case Phase::jump:
        press_jump(player_ref, true);
        state.phase = Phase::done;
        break;
    case Phase::done:
        return false;
    }
    return true;
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    WindCharge* charge = module();
    std::lock_guard lock(state_mutex);
    if (charge == nullptr || player == 0) {
        if (state.running) {
            finish(player);
        }
        return;
    }
    sdk::actor::View view;
    if (!sdk::actor::read_view(player_actor, view)) {
        return;
    }
    // only on the ground with a charge in the hotbar, otherwise it switches straight back off
    if (!state.running) {
        state.running = true;
        if (find_wind_charge_slot(player_actor) == -1 || !view.on_ground) {
            finish(player);
            charge->set_enabled(false);
            return;
        }
        state.saved_slot = sdk::actor::selected_slot(player_actor);
        state.ticked_at = Clock::now();
    }
    const auto now = Clock::now();
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        if (!game_tick(*charge, player, view)) {
            finish(player);
            charge->set_enabled(false);
            return;
        }
    }
    if (state.turn) {
        rotation::step(*state.turn, view, delta, &state);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    finish(0);
}

}

const Registration registration{install, nullptr, remove};

}
