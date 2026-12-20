#include "modules/player/hitSwap/Hook.hpp"

#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/player/hitSwap/HitSwap.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace bigtittes::engine::hook::impl::hit_swap {
namespace {

using client::feature::impl::player::HitSwap;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
// bedrock enchantment ids
constexpr int kDensity = 39;
constexpr int kBreach = 40;
// a mace hit smashes after falling more than this
constexpr float kSmashFall = 1.5F;
constexpr float kTargetRange = 5.0F;
constexpr float kTargetHalfAngle = 45.0F;
constexpr float kDegrees = logic::kDegreesPerRadian;
using sdk::actor::kHotbarSlots;
constexpr int kNoSwap = -1;
// the target raised its shield too recently for an axe hit to break it; no swap at all then
constexpr int kShieldTooFresh = -2;
constexpr auto kTick = std::chrono::milliseconds(50);

struct State {
    Clock::time_point ticked_at{};
    bool swap_active = false;
    bool swap_attack_pending = false;
    bool breach_swap_pending = false;
    bool stun_slam_active = false;
    bool stun_slam_second_phase = false;
    bool spear_swap = false;
    bool jab_down = false;
    int original_slot = -1;
    int tick_counter = 0;
    // the hit we cancelled goes out again from the swapped slot, against the same target
    std::uint32_t target = 0;
};

State state;

HitSwap* module() {
    return client::feature::Manager::instance().enabled<HitSwap>();
}

bool will_smash(sdk::Actor player) {
    return sdk::actor::fall_distance(player) > kSmashFall;
}

bool is_axe(const sdk::actor::HeldItem& item) {
    return item.name.ends_with("_axe");
}

bool is_sword(const sdk::actor::HeldItem& item) {
    return item.name.ends_with("_sword");
}

bool valid_mace(const HitSwap& swap, std::uintptr_t player, int slot, bool require_enchant) {
    const auto player_ref = sdk::Actor::from_address(player);
    sdk::actor::HeldItem item;
    if ((swap.smash_only() && !will_smash(player_ref)) || !sdk::actor::hotbar_item(player_ref, slot, item) ||
        item.name != "mace") {
        return false;
    }
    if (!require_enchant) {
        return true;
    }
    if (swap.density_maces() && sdk::actor::enchant_level(player_ref, slot, kDensity) > 0) {
        return true;
    }
    if (swap.breach_maces() && sdk::actor::enchant_level(player_ref, slot, kBreach) > 0) {
        return true;
    }
    return !swap.density_maces() && !swap.breach_maces();
}

bool has_mace_in_hotbar(const HitSwap& swap, std::uintptr_t player) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (valid_mace(swap, player, slot, true)) {
            return true;
        }
    }
    return false;
}

// only enchanted maces count once one with a wanted enchantment is in the hotbar
bool filter_by_enchant(const HitSwap& swap, std::uintptr_t player) {
    return (swap.density_maces() || swap.breach_maces()) && has_mace_in_hotbar(swap, player);
}

int find_mace_slot(const HitSwap& swap, std::uintptr_t player) {
    const bool require = filter_by_enchant(swap, player);
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (valid_mace(swap, player, slot, require)) {
            return slot;
        }
    }
    return kNoSwap;
}

// the closest player within 5 blocks and 45 degrees of where we look
std::uint32_t target_player(sdk::Actor player) {
    float eye[3]{};
    float rotation[2]{};
    std::uint32_t self = 0;
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2) ||
        !sdk::entity::read_bytes(player.address() + kContextIdentifier, &self, sizeof(self))) {
        return 0;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player.address(), targets);
    std::uint32_t closest = 0;
    float closest_distance = kTargetRange;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (!target.player || target.identifier == self) {
            continue;
        }
        const float dx = target.position[0] - eye[0];
        const float dy = target.position[1] - eye[1];
        const float dz = target.position[2] - eye[2];
        const float gap = std::sqrt(dx * dx + dy * dy + dz * dz);
        float angle = std::fmod(std::atan2(-dx, dz) * kDegrees - rotation[1] + 540.0F, 360.0F) - 180.0F;
        if (gap <= closest_distance && std::abs(angle) <= kTargetHalfAngle) {
            closest_distance = gap;
            closest = target.identifier;
        }
    }
    return closest;
}

bool smash_ready(sdk::Actor player, std::uint32_t target) {
    return target != 0 && sdk::actor::has_flag(player, target, sdk::actor::flag::blocking);
}

int find_weapon_slot(const HitSwap& swap, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    const int selected = sdk::actor::selected_slot(player_ref);
    const bool require = filter_by_enchant(swap, player);
    const std::uint32_t target = target_player(player_ref);
    const bool target_using = target != 0 && sdk::actor::has_flag(player_ref, target, sdk::actor::flag::using_item);
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (slot == selected || !sdk::actor::hotbar_item(player_ref, slot, item)) {
            continue;
        }
        if (swap.axes() && is_axe(item) && target_using) {
            return smash_ready(player_ref, target) ? slot : kShieldTooFresh;
        }
        if (swap.maces() && valid_mace(swap, player, slot, require)) {
            return slot;
        }
        if (swap.swords() && is_sword(item)) {
            return slot;
        }
    }
    return kNoSwap;
}

int find_spear_slot(const HitSwap& swap, std::uintptr_t player, std::uintptr_t target) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!swap.spears() || swap.spear_chance() <= 0.0) return kNoSwap;
    sdk::actor::View own;
    sdk::actor::View victim;
    if (!sdk::actor::read_view(player_ref, own) || !sdk::actor::read_view(sdk::Actor::from_address(target), victim) ||
        std::hypot(own.x - victim.x, own.y - victim.y, own.z - victim.z) > swap.spear_distance() ||
        std::uniform_real_distribution<double>(0.0, 100.0)(logic::random_engine()) >= swap.spear_chance()) {
        return kNoSwap;
    }
    const int selected = sdk::actor::selected_slot(player_ref);
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (slot != selected && sdk::actor::hotbar_item(player_ref, slot, item) && item.name.ends_with("_spear")) {
            return slot;
        }
    }
    return kNoSwap;
}

bool can_handle(const HitSwap& swap, std::uintptr_t player) {
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return false;
    }
    return !swap.limit_to_items() || sdk::actor::held_matches(sdk::Actor::from_address(player), swap.allowed_items());
}

void attack_target(sdk::Actor player) {
    const std::uintptr_t actor = sdk::actor::actor_of(player, state.target).address();
    float position[3]{};
    if (actor == 0 ||
        !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(actor), kStateVector, kStateVectorSize), position, 3)) {
        return;
    }
    sdk::actor::swing(player);
    sdk::actor::attack(player, sdk::Actor::from_address(actor), position);
}

void start_swap(sdk::Actor player, int slot) {
    state.original_slot = sdk::actor::selected_slot(player);
    sdk::actor::select_slot(player, slot);
    state.swap_active = true;
    state.tick_counter = 0;
    state.swap_attack_pending = true;
}

// the click (ours or the autoclicker's) about to hit; false cancels it so the swapped weapon hits instead
bool on_attack(std::uintptr_t, std::uintptr_t target) {
    const HitSwap* swap = module();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (swap == nullptr || player == 0 || state.swap_active || !can_handle(*swap, player) ||
        sdk::actor::has_flag(sdk::Actor::from_address(player), sdk::actor::flag::using_item) || target == 0) {
        return true;
    }
    std::uint32_t identifier = 0;
    if (!sdk::entity::read_bytes(target + kContextIdentifier, &identifier, sizeof(identifier))) {
        return true;
    }
    sdk::actor::HeldItem held;
    const bool holding = sdk::actor::held_item(sdk::Actor::from_address(player), held) && !held.name.empty();
    const std::uint32_t victim = target_player(sdk::Actor::from_address(player));
    const int mace_slot = find_mace_slot(*swap, player);
    if (swap->stun_slam() && holding && smash_ready(sdk::Actor::from_address(player), victim) && mace_slot >= 0) {
        if (is_axe(held)) {
            // the axe hit goes through and breaks the shield, the mace follows next tick
            state.original_slot = sdk::actor::selected_slot(sdk::Actor::from_address(player));
            state.breach_swap_pending = true;
            state.swap_active = true;
            state.tick_counter = 0;
            state.target = identifier;
            return true;
        }
        if (const int axe_slot = sdk::actor::other_axe_slot(sdk::Actor::from_address(player)); axe_slot >= 0) {
            state.target = identifier;
            start_swap(sdk::Actor::from_address(player), axe_slot);
            state.stun_slam_active = true;
            return false;
        }
    }
    if (const int spear_slot = find_spear_slot(*swap, player, target); spear_slot >= 0) {
        state.target = identifier;
        start_swap(sdk::Actor::from_address(player), spear_slot);
        state.spear_swap = true;
        return false;
    }
    if (const int weapon_slot = find_weapon_slot(*swap, player); weapon_slot >= 0) {
        state.target = identifier;
        start_swap(sdk::Actor::from_address(player), weapon_slot);
        return false;
    }
    return true;
}

void game_tick(const HitSwap& swap, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (state.jab_down) {
        platform::input::send(platform::input::Action::attack, false);
        state.jab_down = false;
    }
    if (state.breach_swap_pending && state.swap_active && state.tick_counter >= 1) {
        if (const int mace_slot = find_mace_slot(swap, player); mace_slot != kNoSwap) {
            sdk::actor::select_slot(player_ref, mace_slot);
            attack_target(player_ref);
        }
        state.breach_swap_pending = false;
        return;
    }
    if (state.swap_attack_pending && state.swap_active) {
        if (state.spear_swap) {
            sdk::actor::HeldItem held;
            if (can_handle(swap, player) && sdk::actor::actor_of(player_ref, state.target).address() != 0 &&
                sdk::actor::held_item(player_ref, held) && held.name.ends_with("_spear")) {
                platform::input::send(platform::input::Action::attack, false);
                platform::input::send(platform::input::Action::attack, true);
                state.jab_down = true;
            }
        } else {
            attack_target(player_ref);
        }
        state.swap_attack_pending = false;
        if (state.stun_slam_active) {
            state.stun_slam_second_phase = true;
        }
    }
    if (state.stun_slam_active && state.swap_active && state.stun_slam_second_phase && state.tick_counter >= 1) {
        if (const int mace_slot = find_mace_slot(swap, player); mace_slot != kNoSwap) {
            sdk::actor::select_slot(player_ref, mace_slot);
            attack_target(player_ref);
        }
        state.stun_slam_second_phase = false;
        state.stun_slam_active = false;
        return;
    }
    if (state.swap_active) {
        const int restore_delay = state.stun_slam_active || state.stun_slam_second_phase ? 2 : 1;
        if (state.tick_counter++ > restore_delay) {
            if (state.original_slot != -1) {
                sdk::actor::select_slot(player_ref, state.original_slot);
                state.original_slot = -1;
            }
            state.swap_active = false;
            state.spear_swap = false;
            state.tick_counter = 0;
            state.stun_slam_active = false;
            state.stun_slam_second_phase = false;
        }
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    const HitSwap* swap = module();
    if (!local_player_ref) {
        return;
    }
    // turned off mid swap: the original slot goes back from the game thread
    if (swap == nullptr) {
        if (state.swap_active) {
            reset();
        }
        return;
    }
    const auto now = Clock::now();
    if (now - state.ticked_at < kTick) {
        return;
    }
    state.ticked_at = now;
    game_tick(*swap, player);
}

void install() {
    local_player::listen_turn(&on_turn);
    game_mode::filter_attack(&on_attack);
}

}

void reset() {
    if (state.jab_down) {
        platform::input::send(platform::input::Action::attack, false);
    }
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (player != 0 && state.original_slot != -1) {
        sdk::actor::select_slot(sdk::Actor::from_address(player), state.original_slot);
    }
    state = State{};
}

const Registration registration{install, nullptr, reset};

}
