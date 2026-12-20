#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/player/autoHotbar/AutoHotbar.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/ui/Screen.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

namespace bigtittes::engine::hook::impl::auto_hotbar {
namespace {

using client::feature::impl::player::AutoHotbar;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
constexpr int kInventorySlots = 27;
using sdk::actor::kHotbarSlots;
constexpr auto kScreenGone = std::chrono::milliseconds(250);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);

struct Slot {
    std::string_view collection;
    int index = 0;

    bool operator==(const Slot&) const = default;
};

struct State {
    bool open_pending = false;
    bool opened = false;
    bool close_pending = false;
    bool clicked = false;
    Clock::time_point requested_at{};
    Clock::time_point screen_ticked{};
    Clock::time_point clicked_at{};
    std::deque<container::Move> moves;
    std::vector<Slot> touched;
    bool was_enabled = false;
};

std::mutex state_mutex;
State state;

AutoHotbar* module() {
    return client::feature::Manager::instance().enabled<AutoHotbar>();
}

// reads a slot either from the open screen or, outside one, from the player's inventory
using Reader = std::function<bool(const Slot&, sdk::actor::HeldItem&)>;

Reader screen_reader(void* controller) {
    return [controller](const Slot& slot, sdk::actor::HeldItem& item) {
        return container::read_item(controller, slot.collection, slot.index, item);
    };
}

Reader player_reader(sdk::Actor player) {
    return [player](const Slot& slot, sdk::actor::HeldItem& item) {
        const int index = slot.collection == kHotbarItems ? slot.index : kHotbarSlots + slot.index;
        return sdk::actor::inventory_item(player, index, item) && item.count > 0 && !item.name.empty() &&
            item.name != "air";
    };
}

bool touched(const Slot& slot) {
    return std::find(state.touched.begin(), state.touched.end(), slot) != state.touched.end();
}

bool matches(const sdk::actor::HeldItem& item, const client::feature::setting::Hotbar::Rule& rule) {
    return item.name == rule.name && (rule.aux < 0 || item.aux == rule.aux);
}

// the slot already holding the item, or the first one elsewhere that does: the inventory first, then the hotbar
std::optional<Slot> best_source(const Reader& read, int target, const client::feature::setting::Hotbar::Rule& rule) {
    const Slot target_slot{kHotbarItems, target};
    sdk::actor::HeldItem item;
    if (read(target_slot, item) && matches(item, rule)) {
        return target_slot;
    }
    for (int index = 0; index < kInventorySlots; ++index) {
        const Slot slot{kInventoryItems, index};
        if (!touched(slot) && read(slot, item) && matches(item, rule)) {
            return slot;
        }
    }
    for (int index = 0; index < kHotbarSlots; ++index) {
        const Slot slot{kHotbarItems, index};
        if (index != target && !touched(slot) && read(slot, item) && matches(item, rule)) {
            return slot;
        }
    }
    return std::nullopt;
}

bool first_empty_hotbar(const Reader& read, int target) {
    for (int index = 0; index < kHotbarSlots; ++index) {
        sdk::actor::HeldItem item;
        if (!read({kHotbarItems, index}, item)) {
            return index == target;
        }
    }
    return false;
}

// one move at a time, re-planned after each, so every rule sees the hotbar as it now is
// `moves` null only asks whether anything would move
bool plan(const AutoHotbar& hotbar, const Reader& read, std::deque<container::Move>* moves) {
    const auto layout = hotbar.layout();
    for (int target = 0; target < kHotbarSlots; ++target) {
        const auto& rule = layout[static_cast<std::size_t>(target)];
        if (rule.empty()) {
            continue;
        }
        const auto source = best_source(read, target, rule);
        const Slot target_slot{kHotbarItems, target};
        if (!source) {
            continue;
        }
        if (*source == target_slot) {
            if (moves != nullptr) {
                state.touched.push_back(target_slot);
            }
            continue;
        }
        if (moves == nullptr) {
            return true;
        }
        state.touched.push_back(target_slot);
        state.touched.push_back(*source);
        sdk::actor::HeldItem occupant;
        const bool empty = !read(target_slot, occupant);
        // shift-clicking from the inventory lands in the first empty hotbar slot, so that's used when it's this one
        if (empty && source->collection == kInventoryItems && first_empty_hotbar(read, target)) {
            moves->push_back({source->collection, source->index});
        } else {
            moves->push_back({source->collection, source->index, kHotbarItems, target});
        }
        return true;
    }
    return false;
}

void finish(AutoHotbar& hotbar, void* controller) {
    if (state.opened || hotbar.on_key()) {
        container::close(controller);
    }
    state.opened = false;
    state.close_pending = false;
    state.clicked = false;
    state.touched.clear();
    state.moves.clear();
    if (hotbar.on_key()) {
        hotbar.set_enabled(false);
    }
}

void on_screen(void* controller) {
    AutoHotbar* hotbar = module();
    if (hotbar == nullptr || !container::is_inventory(controller)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    state.screen_ticked = Clock::now();
    state.open_pending = false;
    if (state.close_pending) {
        finish(*hotbar, controller);
        return;
    }
    if (!state.moves.empty()) {
        if (Clock::now() - state.clicked_at >= std::chrono::duration<double, std::milli>(hotbar->delay())) {
            container::perform(controller, state.moves.front());
            state.moves.pop_front();
            state.clicked_at = Clock::now();
            state.clicked = true;
        }
        return;
    }
    if (plan(*hotbar, screen_reader(controller), &state.moves)) {
        return;
    }
    if (hotbar->on_key() || (state.clicked && state.opened)) {
        state.close_pending = true;
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    AutoHotbar* hotbar = module();
    std::lock_guard lock(state_mutex);
    if (hotbar == nullptr || player == 0) {
        state = {};
        return;
    }
    const auto now = Clock::now();
    if (!state.was_enabled) {
        state = {};
        state.was_enabled = true;
        state.open_pending = hotbar->on_key();
    }
    if (sdk::actor::is_creative(player_actor)) {
        return;
    }
    if (now - state.screen_ticked < kScreenGone) {
        return;
    }
    // the screen is gone: an on-key run that lost its screen is over
    if (hotbar->on_key() && state.opened && now - state.requested_at > kOpenGrace) {
        state = {};
        hotbar->set_enabled(false);
        return;
    }
    state.opened = state.opened && now - state.requested_at <= kOpenGrace;
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return;
    }
    // toggle with open inventory opens it whenever the hotbar is out of order
    if (!hotbar->on_key() && hotbar->open_inventory() && !state.open_pending && now - state.requested_at > kOpenGrace) {
        state.touched.clear();
        state.open_pending = plan(*hotbar, player_reader(player_actor), nullptr);
    }
    if (state.open_pending && !state.opened) {
        if (sdk::ui::open_inventory(local_player_ref)) {
            state.opened = true;
            state.requested_at = now;
        }
        state.open_pending = false;
    }
}

void install() {
    container::listen_tick(&on_screen);
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    state = {};
}

}

const Registration registration{install, nullptr, remove};

}
