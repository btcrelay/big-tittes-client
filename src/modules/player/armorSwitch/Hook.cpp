#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/player/armorSwitch/ArmorSwitch.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/ui/Screen.hpp"

#include <array>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string_view>

namespace bigtittes::engine::hook::impl::armor_switch {
namespace {

using client::feature::impl::player::ArmorSwitch;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kArmorItems = "armor_items";
constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
constexpr int kArmorSlots = 4;
constexpr int kInventorySlots = 27;
using sdk::actor::kHotbarSlots;
constexpr auto kScreenGone = std::chrono::milliseconds(250);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);

struct State {
    bool running = false;
    bool open_requested = false;
    bool planned = false;
    bool finished = false;
    Clock::time_point requested_at{};
    Clock::time_point screen_ticked{};
    Clock::time_point clicked_at{};
    std::deque<container::Move> moves;
};

std::mutex state_mutex;
State state;

ArmorSwitch* module() {
    return client::feature::Manager::instance().enabled<ArmorSwitch>();
}

// the material of the first worn piece decides which set is on
std::optional<std::string_view> worn_set(const ArmorSwitch& armor_switch, void* controller) {
    for (int piece = 0; piece < kArmorSlots; ++piece) {
        sdk::actor::HeldItem item;
        if (!container::read_item(controller, kArmorItems, piece, item) || sdk::actor::armor_piece(item.name) < 0) {
            continue;
        }
        for (const std::string_view set : {armor_switch.set_one(), armor_switch.set_two()}) {
            if (item.name.starts_with(set)) {
                return set;
            }
        }
        return std::string_view();
    }
    return std::nullopt;
}

// all four pieces of the other set, each swapped into its armour slot
bool plan(const ArmorSwitch& armor_switch, void* controller) {
    const auto worn = worn_set(armor_switch, controller);
    if (!worn) {
        return false;
    }
    const std::string_view wanted = *worn == armor_switch.set_one() ? armor_switch.set_two() : armor_switch.set_one();
    std::array<std::optional<container::Move>, kArmorSlots> pieces{};
    const auto scan = [&](std::string_view collection, int slots) {
        for (int slot = 0; slot < slots; ++slot) {
            sdk::actor::HeldItem item;
            if (!container::read_item(controller, collection, slot, item) || !item.name.starts_with(wanted)) {
                continue;
            }
            if (const int piece = sdk::actor::armor_piece(item.name); piece >= 0) {
                pieces[static_cast<std::size_t>(piece)] = container::Move{collection, slot, kArmorItems, piece};
            }
        }
    };
    scan(kInventoryItems, kInventorySlots);
    scan(kHotbarItems, kHotbarSlots);
    for (const auto& piece : pieces) {
        if (!piece) {
            return false;
        }
    }
    for (const auto& piece : pieces) {
        state.moves.push_back(*piece);
    }
    return true;
}

void on_screen(void* controller) {
    ArmorSwitch* armor_switch = module();
    if (armor_switch == nullptr || !container::is_inventory(controller)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    if (!state.running) {
        return;
    }
    state.screen_ticked = Clock::now();
    if (state.finished) {
        return;
    }
    if (!state.planned) {
        state.planned = true;
        if (!plan(*armor_switch, controller)) {
            state.finished = true;
            container::close(controller);
            return;
        }
        state.clicked_at = Clock::now();
    }
    if (state.moves.empty()) {
        state.finished = true;
        container::close(controller);
        return;
    }
    if (Clock::now() - state.clicked_at >= std::chrono::duration<double, std::milli>(armor_switch->delay())) {
        container::perform(controller, state.moves.front());
        state.moves.pop_front();
        state.clicked_at = Clock::now();
    }
}

// a one-shot: enabling it opens the inventory, swaps the sets, closes and switches itself off
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    ArmorSwitch* armor_switch = module();
    std::lock_guard lock(state_mutex);
    if (armor_switch == nullptr || player == 0) {
        state = {};
        return;
    }
    if (sdk::actor::is_creative(sdk::as_actor(local_player_ref))) {
        state = {};
        armor_switch->set_enabled(false);
        return;
    }
    const auto now = Clock::now();
    if (!state.running) {
        state = {};
        state.running = true;
    }
    const bool screen_up = now - state.screen_ticked < kScreenGone;
    if ((state.finished && !screen_up) ||
        (state.open_requested && !screen_up && now - state.requested_at > kOpenGrace)) {
        state = {};
        armor_switch->set_enabled(false);
        return;
    }
    if (!state.open_requested && !screen_up) {
        state.open_requested = sdk::ui::open_inventory(local_player_ref);
        state.requested_at = now;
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
