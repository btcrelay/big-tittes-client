#include "modules/movement/spearLunge/SpearLunge.hpp"

#include "engine/hook/Manager.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "modules/Manager.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <chrono>
#include <string_view>

namespace bigtittes::engine::hook::impl::spear_lunge {
namespace {

using client::feature::impl::movement::SpearLunge;
using platform::input::Action;
using Clock = std::chrono::steady_clock;
using namespace std::chrono_literals;

constexpr int kLunge = 41;
constexpr auto kTick = 50ms;

struct State {
    std::uintptr_t player = 0;
    int saved_slot = -1;
    int spear_slot = -1;
    Clock::time_point selected_at{};
    Clock::time_point jabbed_at{};
    Clock::time_point cooldown_until{};
    std::chrono::milliseconds jab_delay{};
    bool sent = false;
    bool attack_down = false;
    bool physical_down = false;
};

State state;

std::chrono::milliseconds jab_cooldown(std::string_view item) {
    if (!item.ends_with("_spear")) return 0ms;
    if (item == "wooden_spear") return 650ms;
    if (item == "stone_spear") return 750ms;
    if (item == "copper_spear") return 850ms;
    if (item == "iron_spear" || item == "golden_spear") return 950ms;
    if (item == "diamond_spear") return 1050ms;
    return 1150ms;
}

void finish(std::uintptr_t player, bool restore) {
    if (state.attack_down) {
        platform::input::send(Action::attack, false);
    }
    if (restore && player != 0 && player == state.player && state.saved_slot >= 0 &&
        sdk::actor::selected_slot(sdk::Actor::from_address(player)) == state.spear_slot) {
        sdk::actor::select_slot(sdk::Actor::from_address(player), state.saved_slot);
    }
    const auto cooldown = state.cooldown_until;
    const bool physical = state.physical_down;
    state = {};
    state.player = player;
    state.cooldown_until = cooldown;
    state.physical_down = physical;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    if (player != state.player) {
        finish(0, false);
        state = {};
        state.player = player;
    }
    const auto now = Clock::now();
    const bool physical = platform::input::held(Action::attack);
    if (player != 0 && physical && !state.physical_down && !state.attack_down) {
        sdk::actor::HeldItem held;
        if (sdk::actor::held_item(player_actor, held)) {
            state.cooldown_until = std::max(state.cooldown_until, now + jab_cooldown(held.name));
        }
    }
    state.physical_down = physical;
    auto* lunge = client::feature::Manager::instance().enabled<SpearLunge>();
    if (lunge == nullptr || player == 0) {
        if (state.spear_slot >= 0) finish(player, true);
        return;
    }
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        if (state.spear_slot >= 0) finish(player, true);
        return;
    }
    if (state.sent) {
        if (state.attack_down && now - state.jabbed_at >= kTick) {
            platform::input::send(Action::attack, false);
            state.attack_down = false;
        }
        if (!state.attack_down && now - state.jabbed_at >= std::chrono::milliseconds(lunge->return_delay())) {
            finish(player, lunge->return_slot());
            lunge->set_enabled(false);
        }
        return;
    }
    if (physical || now < state.cooldown_until || sdk::actor::has_flag(player_actor, sdk::actor::flag::using_item)) return;
    const auto hunger = sdk::actor::attribute(player_actor, sdk::actor::Attribute::hunger);
    if (!hunger || hunger->current < 6.0F || sdk::actor::in_liquid(player_actor) ||
        sdk::actor::has_flag(player_actor, sdk::actor::flag::gliding)) {
        finish(player, true);
        lunge->set_enabled(false);
        return;
    }
    if (state.spear_slot < 0) {
        for (int slot = 0; slot < sdk::actor::kHotbarSlots; ++slot) {
            sdk::actor::HeldItem item;
            if (!sdk::actor::hotbar_item(player_actor, slot, item) || !item.name.ends_with("_spear") ||
                sdk::actor::enchant_level(player_actor, slot, kLunge) <= 0) continue;
            state.saved_slot = sdk::actor::selected_slot(player_actor);
            state.spear_slot = slot;
            state.jab_delay = jab_cooldown(item.name);
            state.selected_at = now;
            sdk::actor::select_slot(player_actor, slot);
            return;
        }
        lunge->set_enabled(false);
        return;
    }
    if (sdk::actor::selected_slot(player_actor) != state.spear_slot ||
        sdk::actor::enchant_level(player_actor, state.spear_slot, kLunge) <= 0) {
        finish(player, true);
        lunge->set_enabled(false);
        return;
    }
    if (now - state.selected_at >= kTick) {
        platform::input::send(Action::attack, true);
        state.attack_down = true;
        state.sent = true;
        state.jabbed_at = now;
        state.cooldown_until = now + state.jab_delay;
    }
}

void install() { local_player::listen_turn(on_turn); }
void remove() { finish(sdk::actor::local_player().address(), true); }

const Registration registration{install, nullptr, remove};

}
}
