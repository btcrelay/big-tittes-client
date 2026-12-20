#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/container/Silent.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/player/autoTotem/AutoTotem.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/ui/Control.hpp"
#include "engine/sdk/ui/Screen.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <random>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::auto_totem {
namespace {

using client::feature::impl::player::AutoTotem;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kArmorItems = "armor_items";
constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
constexpr std::string_view kOffhandItems = "offhand_items";
constexpr int kInventorySlots = 27;
using sdk::actor::kHotbarSlots;
constexpr int kOffhandSlot = 1;
using sdk::entity::component::kContextIdentifier;
// a container screen ticks every game tick; this long without one means it closed
constexpr auto kClosedAfter = std::chrono::milliseconds(250);
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);

struct Click {
    std::string_view collection;
    int slot = 0;
};

struct Timer {
    Clock::time_point since = Clock::now();
    double wait = -1.0;

    void reset(AutoTotem& totem) {
        since = Clock::now();
        wait = totem.delay();
    }
    [[nodiscard]] bool elapsed(AutoTotem& totem) {
        if (wait < 0.0) {
            wait = totem.delay();
        }
        return Clock::now() - since >= std::chrono::duration<double, std::milli>(wait);
    }
};

struct State {
    void* controller = nullptr;
    Clock::time_point screen_ticked{};
    bool opened = false;
    bool silent = false;
    bool acted = false;
    // escape went out; the screen keeps ticking a frame or two before it's gone, and those ticks are ignored
    bool closing = false;
    std::optional<container::HoveredSlot> hovered;
    Clock::time_point hovered_at{};
    Clock::time_point next_move{};
    std::optional<Click> pending_destination;
    Timer delay;
    // silent open holds the movement keys still for a moment after opening
    Clock::time_point suppress_until{};
    // when we asked for the inventory; the screen takes a few frames to start ticking
    Clock::time_point opened_at{};
    Clock::time_point ticked_at{};
};

std::mutex state_mutex;
State state;
void set_hiding(bool hide) {
    container::hide_inventory(&state, hide);
}
std::mt19937 random_engine{std::random_device{}()};

AutoTotem* module() {
    return client::feature::Manager::instance().enabled<AutoTotem>();
}

bool is_totem(const sdk::actor::HeldItem& item) {
    return item.count > 0 && item.name.find("totem") != std::string::npos;
}

bool screen_open() {
    return Clock::now() - state.screen_ticked < kClosedAfter;
}

std::optional<Click> find_totem(AutoTotem& totem, void* controller, int skip_hotbar) {
    if (totem.hover()) {
        if (!state.hovered || Clock::now() - state.hovered_at <
            std::chrono::duration<double, std::milli>(totem.hover_delay())) {
            return std::nullopt;
        }
        const auto& [collection, index] = *state.hovered;
        const bool hotbar = collection == kHotbarItems && index < kHotbarSlots && index != skip_hotbar;
        const bool inventory = collection == kInventoryItems && index < kInventorySlots;
        sdk::actor::HeldItem item;
        if ((!hotbar && !inventory) || !container::read_item(controller, collection, index, item) || !is_totem(item)) {
            return std::nullopt;
        }
        return Click{hotbar ? kHotbarItems : kInventoryItems, index};
    }
    std::vector<Click> found;
    const auto scan = [&](std::string_view collection, int slots) {
        for (int slot = 0; slot < slots; ++slot) {
            sdk::actor::HeldItem item;
            if ((collection != kHotbarItems || slot != skip_hotbar) &&
                container::read_item(controller, collection, slot, item) && is_totem(item)) {
                found.push_back({collection, slot});
            }
        }
    };
    scan(kInventoryItems, kInventorySlots);
    scan(kHotbarItems, kHotbarSlots);
    if (found.empty()) {
        return std::nullopt;
    }
    if (!totem.random_slot()) {
        return found.front();
    }
    return found[std::uniform_int_distribution<std::size_t>(0, found.size() - 1)(random_engine)];
}

bool offhand_item(std::uintptr_t player, sdk::actor::HeldItem& out) {
    std::uint32_t self = 0;
    return player != 0 && sdk::entity::read_bytes(player + kContextIdentifier, &self, sizeof(self)) &&
        sdk::actor::read_stack(targeting::hand_stack(player, self, kOffhandSlot), out) && out.count > 0 &&
        !out.name.empty() && out.name != "air";
}

bool may_replace(const AutoTotem& totem, bool holding, const sdk::actor::HeldItem& item) {
    return !holding || (!is_totem(item) &&
        (!totem.uses_offhand_whitelist() || sdk::actor::item_matches(item, 0, totem.offhand_items())));
}

void close_inventory(const AutoTotem& totem, void* controller) {
    if (state.silent || (totem.close_inventory() && (state.opened || state.acted))) {
        container::close(controller);
        state.closing = true;
    }
    state.opened = false;
    state.silent = false;
    state.acted = false;
    // a hidden screen stays hidden until it's really gone
    if (!state.closing) {
        set_hiding(false);
    }
}

int count_totems(sdk::Actor player);

void on_screen(void* controller) {
    AutoTotem* totem = module();
    if (totem == nullptr || (totem->hover() && !container::can_read_hover()) ||
        !container::has_collection(controller, kArmorItems)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    const auto now = Clock::now();
    if (controller != state.controller || !screen_open()) {
        state.controller = controller;
        state.hovered.reset();
        state.pending_destination.reset();
        state.acted = false;
        state.next_move = {};
        if (!state.opened) state.delay.reset(*totem);
    }
    state.screen_ticked = now;
    if (totem->hover()) {
        const auto hovered = container::hovered_slot(controller);
        if (hovered != state.hovered) {
            state.hovered = hovered;
            state.hovered_at = now;
        }
    }
    if (state.closing || !state.delay.elapsed(*totem)) {
        return;
    }
    if (state.pending_destination) {
        const auto& destination = *state.pending_destination;
        sdk::actor::HeldItem item;
        if (now < state.next_move &&
            (!container::read_item(controller, destination.collection, destination.slot, item) || !is_totem(item))) {
            return;
        }
        state.pending_destination.reset();
    }
    const auto player = sdk::actor::local_player().address();
    const int selected = sdk::actor::selected_slot(sdk::Actor::from_address(player));
    sdk::actor::HeldItem offhand;
    sdk::actor::HeldItem main;
    const bool holding = container::read_item(controller, kOffhandItems, 0, offhand);
    const bool main_totem = selected >= 0 && container::read_item(controller, kHotbarItems, selected, main) &&
        is_totem(main);
    const bool move_offhand = may_replace(*totem, holding, offhand);
    const bool move_main = totem->double_hand() && selected >= 0 && !main_totem;
    if (!move_offhand && !move_main) {
        close_inventory(*totem, controller);
        return;
    }
    const int count = count_totems(sdk::Actor::from_address(player));
    const int equipped = (main_totem && totem->double_hand() ? main.count : 0) + (is_totem(offhand) ? offhand.count : 0);
    const int skip_hotbar = move_main || (main_totem && totem->double_hand() && count > equipped) ? selected : -1;
    if (const auto source = find_totem(*totem, controller, skip_hotbar)) {
        const Click destination{move_offhand ? kOffhandItems : kHotbarItems, move_offhand ? 0 : selected};
        bool moved = true;
        if (move_offhand && !holding) {
            container::take(controller, source->collection, source->slot);
        } else {
            moved = container::swap(controller, source->collection, source->slot, destination.collection,
                                    destination.slot);
        }
        if (moved) {
            state.acted = true;
            state.pending_destination = destination;
            state.next_move = now + kClosedAfter;
        }
        state.delay.reset(*totem);
        return;
    }
    if (!totem->hover() || count <= equipped) {
        close_inventory(*totem, controller);
    }
}

int count_totems(sdk::Actor player) {
    int count = 0;
    for (int slot = 0; slot < kInventorySlots + kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::inventory_item(player, slot, item) && is_totem(item)) {
            count += item.count;
        }
    }
    sdk::actor::HeldItem offhand;
    if (offhand_item(player.address(), offhand) && is_totem(offhand)) {
        count += offhand.count;
    }
    return count;
}

// outside the inventory: count the totems and open the inventory when one needs equipping
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    AutoTotem* totem = module();
    if (totem == nullptr || player == 0) {
        if (auto* any = client::feature::Manager::instance().find<AutoTotem>()) {
            any->set_totem_count(-1);
        }
        return;
    }
    std::lock_guard lock(state_mutex);
    const auto now = Clock::now();
    if (now < state.suppress_until) {
        sdk::actor::clear_walk_input(player_actor);
    }
    if (now - state.ticked_at < kTick) {
        return;
    }
    state.ticked_at = now;
    const int count = count_totems(player_actor);
    totem->set_totem_count(count);
    if (screen_open()) {
        return;
    }
    if (state.closing) {
        state.closing = false;
        state.delay.reset(*totem);
        set_hiding(false);
    }
    if (state.opened && now - state.opened_at < kOpenGrace) {
        return;
    }
    if (state.opened) {
        // the screen we opened went away on its own
        state.opened = false;
        state.silent = false;
        state.acted = false;
        state.hovered.reset();
        set_hiding(false);
    }
    if ((totem->hover() && !container::can_read_hover()) || totem->inventory_only() || !totem->open_inventory() ||
        rendering::is_menu_visible() ||
        !rendering::is_game_cursor_locked()) {
        return;
    }
    sdk::actor::HeldItem offhand;
    sdk::actor::HeldItem main;
    const bool holding = offhand_item(player, offhand);
    const bool main_totem = sdk::actor::held_item(player_actor, main) && is_totem(main);
    const bool need_main = totem->double_hand() && !main_totem && count > (is_totem(offhand) ? offhand.count : 0);
    if (count == 0 || (!may_replace(*totem, holding, offhand) && !need_main)) {
        return;
    }
    if (!state.delay.elapsed(*totem)) {
        return;
    }
    if (sdk::ui::open_inventory(local_player_ref)) {
        state.opened = true;
        state.opened_at = now;
        state.silent = totem->silent_open();
        set_hiding(state.silent);
        if (state.silent) {
            state.suppress_until = now +
                std::chrono::duration_cast<Clock::duration>(
                                       std::chrono::duration<double, std::milli>(totem->silent_move_delay()));
        }
        state.delay.reset(*totem);
    }
}

void install() {
    container::listen_tick(&on_screen);
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    state = {};
    set_hiding(false);
}

}

const Registration registration{install, nullptr, remove};

}
