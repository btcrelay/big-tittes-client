#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/container/Silent.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/player/autoArmor/AutoArmor.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/ui/Screen.hpp"
#include "platform/Input.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "rendering/Overlay.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string_view>

namespace bigtittes::engine::hook::impl::auto_armor {
namespace {

using client::feature::impl::player::AutoArmor;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kArmorItems = "armor_items";
constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
constexpr int kArmorSlots = 4;
constexpr int kInventorySlots = 27;
using sdk::actor::kHotbarSlots;
constexpr int kNoDamage = 999;
constexpr auto kCombatCooldown = std::chrono::seconds(1);
constexpr auto kClosedAfter = std::chrono::milliseconds(250);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);

struct Click {
    std::string_view collection;
    int slot = 0;
};

struct Candidate {
    std::string_view collection;
    int slot = -1;
};

struct State {
    void* controller = nullptr;
    Clock::time_point ticked_at{};
    Clock::time_point opened_at{};
    Clock::time_point clicked_at{};
    Clock::time_point requested_at{};
    Clock::time_point combat_at{};
    std::uint32_t knockbacks = 0;
    double open_wait = 0.0;
    double click_wait = 0.0;
    std::deque<Click> clicks;
    bool requested = false;
    bool closing = false;
    // we opened it silently: hidden until the screen is really gone, movement held still for a moment after opening
    bool silent = false;
    Clock::time_point suppress_until{};
};

std::mutex state_mutex;
State state;
std::atomic_bool open_pending = false;

AutoArmor* module() {
    return client::feature::Manager::instance().enabled<AutoArmor>();
}

bool elapsed(Clock::time_point since, double milliseconds) {
    return Clock::now() - since >= std::chrono::duration<double, std::milli>(milliseconds);
}

double score(const sdk::actor::HeldItem& item) {
    return sdk::actor::armor_score(item.name);
}

bool read_slot(void* controller, std::string_view collection, int slot, sdk::actor::HeldItem& out) {
    return sdk::actor::read_stack(container::slot(controller, collection, slot), out) && out.count > 0 &&
        !out.name.empty() && out.name != "air";
}

std::optional<Candidate> best_for(void* controller, int piece, bool compare_durability) {
    sdk::actor::HeldItem equipped;
    double best_score = 0.0;
    int best_damage = kNoDamage;
    if (read_slot(controller, kArmorItems, piece, equipped)) {
        best_score = score(equipped);
        best_damage = equipped.damage;
    }
    std::optional<Candidate> best;
    const auto consider = [&](std::string_view collection, int slots) {
        for (int slot = 0; slot < slots; ++slot) {
            sdk::actor::HeldItem item;
            if (!read_slot(controller, collection, slot, item) || sdk::actor::armor_piece(item.name) != piece) {
                continue;
            }
            const double item_score = score(item);
            if (item_score > best_score ||
                (compare_durability && item_score == best_score && item.damage < best_damage)) {
                best_score = item_score;
                best_damage = item.damage;
                best = Candidate{collection, slot};
            }
        }
    };
    consider(kInventoryItems, kInventorySlots);
    consider(kHotbarItems, kHotbarSlots);
    return best;
}

bool in_combat(AutoArmor& auto_armor) {
    if (!auto_armor.combat_check()) {
        return false;
    }
    const auto now = Clock::now();
    const std::uint32_t knockbacks = sdk::actor::local_knockbacks();
    if (knockbacks != state.knockbacks || platform::input::clicks_per_second(platform::input::Action::attack) > 0) {
        state.combat_at = now;
    }
    state.knockbacks = knockbacks;
    const bool blocked = now - state.combat_at < kCombatCooldown;
    auto_armor.set_in_combat(blocked);
    return blocked;
}

void on_screen(void* controller) {
    AutoArmor* auto_armor = module();
    if (auto_armor == nullptr || !container::has_collection(controller, kArmorItems)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    const auto now = Clock::now();
    if (controller != state.controller || now - state.ticked_at > kClosedAfter) {
        state.controller = controller;
        state.opened_at = now;
        state.open_wait = 100.0 + auto_armor->delay();
        state.clicks.clear();
    }
    state.ticked_at = now;
    if (!elapsed(state.opened_at, state.open_wait)) {
        return;
    }
    if (!state.clicks.empty()) {
        if (elapsed(state.clicked_at, state.click_wait)) {
            const Click click = state.clicks.front();
            state.clicks.pop_front();
            container::take(controller, click.collection, click.slot);
            state.clicked_at = Clock::now();
            state.click_wait = auto_armor->delay();
        }
        return;
    }
    if (state.closing) {
        container::close(controller);
        state.closing = false;
        state.requested = false;
        return;
    }
    if (in_combat(*auto_armor)) {
        state.opened_at = now;
        return;
    }
    for (int piece = 0; piece < kArmorSlots; ++piece) {
        const auto candidate = best_for(controller, piece, auto_armor->check_durability());
        if (!candidate) {
            continue;
        }
        sdk::actor::HeldItem equipped;
        if (read_slot(controller, kArmorItems, piece, equipped)) {
            state.clicks.push_back({kArmorItems, piece});
        }
        state.clicks.push_back({candidate->collection, candidate->slot});
    }
    if (state.requested && state.clicks.empty()) {
        state.closing = true;
        state.opened_at = now;
        state.open_wait = 100.0 + auto_armor->delay();
    }
}

bool has_upgrade(sdk::Actor player, bool compare_durability) {
    for (int piece = 0; piece < kArmorSlots; ++piece) {
        sdk::actor::HeldItem equipped;
        const bool wearing = sdk::actor::armor_item(player, piece, equipped) && equipped.count > 0 &&
            !equipped.name.empty() && equipped.name != "air";
        const double worn_score = wearing ? score(equipped) : 0.0;
        const int worn_damage = wearing ? equipped.damage : kNoDamage;
        for (int slot = 0; slot < kInventorySlots + kHotbarSlots; ++slot) {
            sdk::actor::HeldItem item;
            if (!sdk::actor::inventory_item(player, slot, item) || item.count == 0 ||
                sdk::actor::armor_piece(item.name) != piece) {
                continue;
            }
            const double item_score = score(item);
            if (item_score > worn_score ||
                (compare_durability && item_score == worn_score && item.damage < worn_damage)) {
                return true;
            }
        }
    }
    return false;
}

// bedrock only moves items through an open screen, so outside of one the inventory gets opened first
void tick() {
    AutoArmor* auto_armor = module();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (auto_armor == nullptr || player == 0 || !auto_armor->open_inventory() || auto_armor->inventory_only() ||
        rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return;
    }
    std::lock_guard lock(state_mutex);
    if (in_combat(*auto_armor) || !elapsed(state.requested_at, 200.0 + auto_armor->delay()) ||
        !has_upgrade(sdk::Actor::from_address(player), auto_armor->check_durability())) {
        return;
    }
    state.requested_at = Clock::now();
    state.requested = true;
    open_pending = true;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    AutoArmor* auto_armor = module();
    std::lock_guard lock(state_mutex);
    const auto now = Clock::now();
    if (now < state.suppress_until) {
        sdk::actor::clear_walk_input(sdk::as_actor(local_player_ref));
    }
    // the hidden inventory stays hidden until its screen stops ticking (or never started, past the open grace)
    if (state.silent && now - state.ticked_at > kClosedAfter &&
        (!state.requested || now - state.requested_at > kOpenGrace)) {
        state.silent = false;
        state.requested = false;
        container::hide_inventory(&state, false);
    }
    if (open_pending.exchange(false) && auto_armor != nullptr && sdk::ui::open_inventory(local_player_ref)) {
        state.silent = auto_armor->silent_open();
        container::hide_inventory(&state, state.silent);
        if (state.silent) {
            state.suppress_until = now +
                std::chrono::duration_cast<Clock::duration>(
                                       std::chrono::duration<double, std::milli>(auto_armor->silent_move_delay()));
        }
    }
}

void install() {
    container::listen_tick(&on_screen);
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    state = {};
    open_pending = false;
    container::hide_inventory(&state, false);
}

}

const Registration registration{install, tick, remove};

}
