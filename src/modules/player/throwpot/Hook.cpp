#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/player/throwpot/Throwpot.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "platform/Input.hpp"
#include "engine/math/Random.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <mutex>
#include <numeric>
#include <random>
#include <vector>

namespace bigtittes::engine::hook::impl::throwpot {
namespace {

using client::feature::impl::player::Throwpot;
using platform::input::Action;
using Clock = std::chrono::steady_clock;

using sdk::actor::kHotbarSlots;
// splash potion data values: healing and healing II
constexpr std::int16_t kHealing = 21;
constexpr std::int16_t kStrongHealing = 22;
constexpr int kSoupHealing = 8;
constexpr auto kKeyHold = std::chrono::milliseconds(51);
// a use pressed in the same instant as the slot change still lands on the old item
constexpr auto kSlotSettle = std::chrono::milliseconds(50);

enum class Step { select, release_held, press, release, drop, wait, restore, done };

struct Item {
    int slot = 0;
    bool soup = false;
};

struct State {
    bool running = false;
    std::vector<Item> items;
    std::size_t current = 0;
    Step step = Step::select;
    int saved_slot = -1;
    int scroll_slot = -1;
    bool restore_use = false;
    Clock::time_point next{};
    Clock::time_point selected_at{};
};

std::mutex state_mutex;
State state;

Throwpot* module() {
    return client::feature::Manager::instance().enabled<Throwpot>();
}

std::mt19937& engine() {
    std::mt19937& generator = logic::random_engine();
    return generator;
}

Clock::duration milliseconds(double value) {
    return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(std::max(value, 0.0)));
}

// the hotbar's healing items; dynamic only takes as many as heal without going over max health
bool collect_healing_items(const Throwpot& pot, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    std::vector<int> slots(kHotbarSlots);
    std::iota(slots.begin(), slots.end(), 0);
    if (pot.random()) {
        std::shuffle(slots.begin(), slots.end(), engine());
    }
    const auto health = sdk::actor::attribute(player_ref, sdk::actor::Attribute::health);
    const float current = health ? std::floor(health->current) : 0.0F;
    const float maximum = health ? health->max : 20.0F;
    int queued_healing = 0;
    for (const int slot : slots) {
        sdk::actor::HeldItem item;
        if (!sdk::actor::hotbar_item(player_ref, slot, item) || item.name.empty() || item.count == 0) {
            continue;
        }
        if (item.name == "mushroom_stew" && pot.soup()) {
            if (pot.single()) {
                state.items.push_back({slot, true});
                break;
            }
            if (queued_healing + kSoupHealing + current > maximum) {
                continue;
            }
            queued_healing += kSoupHealing;
            state.items.push_back({slot, true});
        }
        if (item.name != "splash_potion" || !pot.pots()) {
            continue;
        }
        const bool healing = item.aux == kHealing || item.aux == kStrongHealing;
        if (pot.single() && healing) {
            state.items.push_back({slot, false});
            break;
        }
        const int potion_healing = 4 * ((item.aux == kStrongHealing ? 1 : 0) + 1);
        if (!healing || queued_healing + potion_healing + current > maximum) {
            continue;
        }
        queued_healing += potion_healing;
        state.items.push_back({slot, false});
    }
    return !state.items.empty();
}

// jumps to the slot, or with Scroll walks the hotbar one slot per scroll delay; true once it's there
bool select_slot(const Throwpot& pot, std::uintptr_t player, int target, Clock::time_point now) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!pot.scroll()) {
        sdk::actor::select_slot(player_ref, target);
        state.selected_at = now;
        return true;
    }
    if (state.scroll_slot == -1) {
        state.scroll_slot = sdk::actor::selected_slot(player_ref);
    }
    sdk::actor::select_slot(player_ref, state.scroll_slot);
    state.selected_at = now;
    if (state.scroll_slot == target) {
        state.scroll_slot = -1;
        return true;
    }
    state.scroll_slot += target > state.scroll_slot ? 1 : -1;
    state.next = now + milliseconds(pot.scroll_delay());
    return false;
}

// one item at a time: select, let go of a held use for soup, tap use, drop the bowl, wait the delay
void step(const Throwpot& pot, std::uintptr_t player) {
    const auto now = Clock::now();
    if (now < state.next) {
        return;
    }
    if (state.current >= state.items.size() && state.step != Step::restore && state.step != Step::done) {
        state.step = Step::restore;
    }
    const Item item = state.current < state.items.size() ? state.items[state.current] : Item{};
    switch (state.step) {
    case Step::select:
        if (select_slot(pot, player, item.slot, now)) {
            state.step = Step::release_held;
        }
        break;
    case Step::release_held:
        if (platform::input::held(Action::use) && item.soup) {
            platform::input::send(Action::use, false);
            state.restore_use = true;
            state.next = now + kKeyHold;
        }
        state.step = Step::press;
        break;
    case Step::press:
        if (now - state.selected_at < kSlotSettle) {
            state.next = state.selected_at + kSlotSettle;
            break;
        }
        platform::input::send(Action::use, true);
        state.next = now + kKeyHold;
        state.step = Step::release;
        break;
    case Step::release:
        platform::input::send(Action::use, false);
        state.step = pot.throw_bowls() && item.soup ? Step::drop : Step::wait;
        break;
    case Step::drop:
        sdk::actor::drop_selected();
        state.next = now + kKeyHold;
        state.step = Step::wait;
        break;
    case Step::wait:
        state.next = now + milliseconds(pot.delay());
        ++state.current;
        state.step = Step::select;
        break;
    case Step::restore:
        if (!select_slot(pot, player, state.saved_slot, now)) {
            break;
        }
        if (state.restore_use) {
            platform::input::send(Action::use, true);
        }
        state.step = Step::done;
        break;
    case Step::done:
        break;
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    Throwpot* pot = module();
    std::lock_guard lock(state_mutex);
    if (pot == nullptr || player == 0) {
        // switched off mid item: nothing we pressed stays down
        if (state.step == Step::release) {
            platform::input::send(Action::use, false);
        }
        state = State{};
        return;
    }
    if (!state.running) {
        state = State{};
        state.running = true;
        if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked() ||
            !collect_healing_items(*pot, player)) {
            state = State{};
            pot->set_enabled(false);
            return;
        }
        state.saved_slot = sdk::actor::selected_slot(sdk::as_actor(local_player_ref));
        std::stable_sort(state.items.begin(), state.items.end(), [](const Item& first, const Item& second) {
            return std::abs(first.slot - state.saved_slot) < std::abs(second.slot - state.saved_slot);
        });
    }
    step(*pot, player);
    if (state.step == Step::done) {
        state = State{};
        pot->set_enabled(false);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    state = State{};
}

}

const Registration registration{install, nullptr, remove};

}
