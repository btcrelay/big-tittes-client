#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/fastPlace/FastPlace.hpp"
#include "modules/movement/scaffold/Scaffold.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "rendering/Overlay.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <chrono>

namespace bigtittes::engine::hook::impl::fast_place {
namespace {

using client::feature::impl::misc::FastPlace;
using Clock = std::chrono::steady_clock;

constexpr int kGameDelay = 4;
constexpr double kTickMs = 50.0;
constexpr double kReleaseMs = 30.0;

Clock::time_point tapped_at{};
bool released = false;

double since(Clock::time_point at) {
    return std::chrono::duration<double, std::milli>(Clock::now() - at).count();
}

void send_right(bool down) {
    platform::input::send(platform::input::Action::use, down);
}

bool held_allowed(const FastPlace& fast_place, std::uintptr_t actor) {
    if (fast_place.held_item() == FastPlace::Held::all) {
        return true;
    }
    sdk::actor::HeldItem item;
    if (!sdk::actor::held_item(sdk::Actor::from_address(actor), item) || item.count == 0) {
        return false;
    }
    if (fast_place.held_item() == FastPlace::Held::blocks) {
        return item.block;
    }
    return item.name == "snowball" || item.name == "egg" ||
        item.name == "splash_potion" || item.name == "lingering_potion";
}

bool scaffold_clicking() {
    auto* scaffold = client::feature::Manager::instance().find<client::feature::impl::movement::Scaffold>();
    return scaffold != nullptr && scaffold->is_enabled();
}

void finish_tap() {
    if (released) {
        send_right(platform::input::held(platform::input::Action::use));
        released = false;
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    if (released && since(tapped_at) >= kReleaseMs) {
        finish_tap();
    }
    auto* fast_place = client::feature::Manager::instance().find<FastPlace>();
    if (fast_place == nullptr || !fast_place->is_enabled() || fast_place->delay() >= kGameDelay || released ||
        !platform::input::held(platform::input::Action::use) || rendering::is_menu_visible() ||
        !rendering::is_game_cursor_locked() || scaffold_clicking() || !held_allowed(*fast_place, player)) {
        return;
    }
    if (since(tapped_at) < std::max(1, fast_place->delay()) * kTickMs) {
        return;
    }
    send_right(false);
    released = true;
    tapped_at = Clock::now();
}

void install() {
    local_player::listen_turn(&on_turn);
}

}

const Registration registration{install, nullptr, finish_tap};

}
