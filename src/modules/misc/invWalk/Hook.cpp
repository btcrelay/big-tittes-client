#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/invWalk/InvWalk.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"

#include <imgui.h>

#include <atomic>
#include <chrono>
#include <cstdint>
#include <string_view>
#include <utility>

namespace bigtittes::engine::hook::impl::inv_walk {
namespace {

using client::feature::impl::misc::InvWalk;
using Clock = std::chrono::steady_clock;
using platform::input::Action;

constexpr std::string_view kContainerItems = "container_items";
// a container screen ticks every game tick; this long without one means it closed
constexpr auto kScreenGone = std::chrono::milliseconds(150);
constexpr auto kTick = std::chrono::milliseconds(50);
// MoveInputComponent holds the key bits twice: +0x0 is what key presses set and movement reads, +0x10 is the copy the
// input step turns into the walk vector {left, forward}. screens leave the first one empty, so both get written
constexpr std::uintptr_t kComponentPressed = 0x0;
constexpr std::uintptr_t kComponentKeys = 0x10;
constexpr std::uintptr_t kComponentVector = 0x24;

constexpr std::pair<Action, std::uint32_t> kWalkKeys[]{{Action::forward, sdk::actor::move_forward},
                                                       {Action::back, sdk::actor::move_back},
                                                       {Action::left, sdk::actor::move_left},
                                                       {Action::right, sdk::actor::move_right},
                                                       {Action::jump, sdk::actor::move_jump}};

Mid compute_hook;
Detour menu_hook;
std::atomic<Clock::rep> screen_ticked{0};
std::atomic_bool block_container = false;
bool binds_held = false;
Clock::time_point turned_at{};

InvWalk* module() {
    return client::feature::Manager::instance().enabled<InvWalk>();
}

// the game's own screens that hold the inventory; chat and the like never tick a container
void on_container(void* controller) {
    block_container = container::has_collection(controller, kContainerItems);
    screen_ticked = Clock::now().time_since_epoch().count();
}

bool screen_open() {
    return Clock::now() - Clock::time_point(Clock::duration(screen_ticked.load())) < kScreenGone;
}

bool handles_screen(const InvWalk& walk) {
    return screen_open() && !(walk.inventory_only() && block_container.load());
}

// the walk vector the keys make, like computeLeaf: x > 0 is left, diagonals normalised
void write_vector(std::uintptr_t component) {
    float vector[2]{
        (platform::input::held(Action::left) ? 1.0F : 0.0F) - (platform::input::held(Action::right) ? 1.0F : 0.0F),
        (platform::input::held(Action::forward) ? 1.0F : 0.0F) - (platform::input::held(Action::back) ? 1.0F : 0.0F)};
    if (vector[0] != 0.0F && vector[1] != 0.0F) {
        vector[0] *= 0.70710678F;
        vector[1] *= 0.70710678F;
    }
    sdk::entity::write_bytes(component + kComponentVector, vector, sizeof(vector));
}

// the held keys as the move input's raw bits; the rest of the bits stay as the game left them
std::uint32_t with_held_keys(std::uint32_t raw, bool sneak) {
    for (const auto& [action, bit] : kWalkKeys) {
        raw = platform::input::held(action) ? raw | bit : raw & ~bit;
    }
    if (sneak) {
        raw = platform::input::held(Action::sneak) ? raw | sdk::actor::move_sneak : raw & ~sdk::actor::move_sneak;
    }
    return raw;
}

void write_keys(std::uintptr_t component, bool sneak) {
    for (const std::uintptr_t offset : {kComponentPressed, kComponentKeys}) {
        std::uint32_t raw = 0;
        if (!sdk::entity::read_bytes(component + offset, &raw, sizeof(raw))) {
            continue;
        }
        if (const std::uint32_t held = with_held_keys(raw, sneak); held != raw) {
            sdk::entity::write_bytes(component + offset, &held, sizeof(held));
        }
    }
    write_vector(component);
}

// the game sets a key's move bit only when the key goes down, and screens swallow those, so the held keys are
// mirrored straight into the move input every tick
void synchronize(sdk::Actor player, bool sneak) {
    const std::uintptr_t state = sdk::actor::move_input_state(player);
    if (state == 0) {
        return;
    }
    write_keys(state - kComponentKeys, sneak);
}

void on_tick(std::uintptr_t) {
    if (!local_player::on_game_thread()) {
        return;
    }
    const InvWalk* walk = module();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (player == 0) {
        return;
    }
    if (walk != nullptr && handles_screen(*walk)) {
        binds_held = true;
        synchronize(sdk::Actor::from_address(player), walk->sneak());
        return;
    }
    // leaving the screen hands every key back as it's physically held
    if (binds_held) {
        synchronize(sdk::Actor::from_address(player), true);
    }
    binds_held = false;
}

// arrow keys turn the head while a screen holds the mouse: 3 degrees of pitch and 5 of yaw a tick
void on_turn(sdk::LocalPlayer, float* delta) {
    const InvWalk* walk = module();
    if (walk == nullptr || !walk->rotate() || delta == nullptr || !handles_screen(*walk)) {
        return;
    }
    const auto now = Clock::now();
    if (now - turned_at < kTick) {
        return;
    }
    turned_at = now;
    if (ImGui::GetCurrentContext() == nullptr) {
        return;
    }
    // the turn delta runs opposite to pitch: adding to it looks up
    if (ImGui::IsKeyDown(ImGuiKey_UpArrow)) {
        delta[0] += 3.0F;
    }
    if (ImGui::IsKeyDown(ImGuiKey_DownArrow)) {
        delta[0] -= 3.0F;
    }
    if (ImGui::IsKeyDown(ImGuiKey_LeftArrow)) {
        delta[1] -= 5.0F;
    }
    if (ImGui::IsKeyDown(ImGuiKey_RightArrow)) {
        delta[1] += 5.0F;
    }
}

// MoveInput's per-tick step (component in rdx): the held keys go in before the game copies them out
void on_compute(Registers& registers) {
    const InvWalk* walk = module();
    if (walk == nullptr || registers.arg(1) == 0 || !handles_screen(*walk)) {
        return;
    }
    write_keys(registers.arg(1), walk->sneak());
}

// with a screen up the game drops the walk keys before they reach the player; telling it no menu is showing keeps them
bool on_not_showing_menus(void* level) {
    const bool showing_none = menu_hook.call<bool>(level);
    const InvWalk* walk = module();
    return showing_none || (walk != nullptr && handles_screen(*walk) && sdk::actor::local_player());
}

void install() {
    if (!menu_hook) {
        menu_hook.attach(
            memory::resolve<void>(offsets::ExternalDataMultiPlayerLevel::IsInWorldAndNotShowingAnyMenuScreens),
            reinterpret_cast<void*>(&on_not_showing_menus));
    }
    if (auto* compute = memory::resolve<void>(offsets::MoveInput::ComputeFromComponent);
        compute != nullptr && !compute_hook) {
        compute_hook.attach<on_compute>(compute);
    }
    container::listen_tick(&on_container);
    auth_input::listen_write(&on_tick);
    local_player::listen_turn(&on_turn);
}

}

void remove() {
    compute_hook.detach();
    menu_hook.detach();
}

const Registration registration{install, nullptr, remove};

}
