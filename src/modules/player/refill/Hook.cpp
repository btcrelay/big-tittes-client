#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/player/refill/Refill.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/ui/Screen.hpp"

#include <algorithm>
#include <chrono>
#include <cstdint>
#include <deque>
#include <mutex>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::refill {
namespace {

using client::feature::impl::player::Refill;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
constexpr int kInventorySlots = 27;
using sdk::actor::kHotbarSlots;
constexpr int kRows = 3;
// bedrock potion aux values for instant health and instant health II
constexpr std::int16_t kHealing = 21;
constexpr std::int16_t kStrongHealing = 22;
constexpr auto kScreenGone = std::chrono::milliseconds(250);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);

struct State {
    bool running = false;
    bool open_requested = false;
    Clock::time_point requested_at{};
    Clock::time_point screen_ticked{};
    bool finished = false;
    std::deque<container::Move> moves;
    Clock::time_point clicked_at{};
    double wait = 0.0;
};

std::mutex state_mutex;
State state;
std::mt19937 random_engine{std::random_device{}()};

Refill* module() {
    return client::feature::Manager::instance().enabled<Refill>();
}

bool healing(const Refill& refill, const sdk::actor::HeldItem& item) {
    const bool pot = item.name == "splash_potion" && (item.aux == kHealing || item.aux == kStrongHealing);
    const bool soup = item.name == "mushroom_stew";
    switch (refill.type()) {
    case Refill::Type::pots:
        return pot;
    case Refill::Type::soup:
        return soup;
    default:
        return pot || soup;
    }
}

// hotbar slots a healing item can go into: empty ones, and with hotbar clear the junk (one stack of each kept item
// stays)
template <typename Read>
std::vector<int> target_slots(const Refill& refill, Read read) {
    std::vector<int> targets;
    std::vector<std::string> kept;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!read(slot, item)) {
            targets.push_back(slot);
            continue;
        }
        if (!refill.hotbar_clear() || healing(refill, item)) {
            continue;
        }
        if (sdk::actor::item_matches(item, slot + 1, refill.allowed_items()) &&
            std::find(kept.begin(), kept.end(), item.name) == kept.end()) {
            kept.push_back(item.name);
            continue;
        }
        targets.push_back(slot);
    }
    return targets;
}

bool worth_running(const Refill& refill, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    const auto hotbar = [&](int slot, sdk::actor::HeldItem& item) {
        return sdk::actor::hotbar_item(player_ref, slot, item) && item.count > 0 && !item.name.empty() &&
            item.name != "air";
    };
    if (target_slots(refill, hotbar).empty()) {
        return false;
    }
    for (int slot = kHotbarSlots; slot < kHotbarSlots + kInventorySlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::inventory_item(player_ref, slot, item) && item.count > 0 && healing(refill, item)) {
            return true;
        }
    }
    return false;
}

// the inventory slots to take from, row by row or column by column
std::vector<int> scan_order(bool vertical) {
    std::vector<int> order;
    for (int index = 0; index < kInventorySlots; ++index) {
        order.push_back(vertical ? (index % kRows) * kHotbarSlots + index / kRows : index);
    }
    return order;
}

bool plan(Refill& refill, void* controller) {
    const auto hotbar = [&](int slot, sdk::actor::HeldItem& item) {
        return container::read_item(controller, kHotbarItems, slot, item);
    };
    const std::vector<int> targets = target_slots(refill, hotbar);
    std::vector<int> found;
    for (const int slot : scan_order(refill.vertical())) {
        sdk::actor::HeldItem item;
        if (container::read_item(controller, kInventoryItems, slot, item) && healing(refill, item)) {
            found.push_back(slot);
        }
    }
    if (found.empty() || targets.empty()) {
        return false;
    }
    if (refill.scatter()) {
        std::shuffle(found.begin(), found.end(), random_engine);
    }
    for (std::size_t index = 0; index < targets.size() && index < found.size(); ++index) {
        sdk::actor::HeldItem occupant;
        if (refill.hotbar_clear() && hotbar(targets[index], occupant)) {
            state.moves.push_back({kInventoryItems, found[index], kHotbarItems, targets[index]});
            continue;
        }
        state.moves.push_back({kInventoryItems, found[index]});
        // now and then a second click, like a hurried double click
        if (std::uniform_real_distribution<double>(0.0, 1.0)(random_engine) <= 0.2) {
            state.moves.push_back({kInventoryItems, found[index]});
        }
    }
    return true;
}

void on_screen(void* controller) {
    Refill* refill = module();
    if (refill == nullptr || !container::is_inventory(controller)) {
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
    if (!state.moves.empty()) {
        if (refill->instant()) {
            while (!state.moves.empty()) {
                container::perform(controller, state.moves.front());
                state.moves.pop_front();
            }
        } else if (Clock::now() - state.clicked_at >= std::chrono::duration<double, std::milli>(state.wait)) {
            container::perform(controller, state.moves.front());
            state.moves.pop_front();
            state.clicked_at = Clock::now();
            state.wait = refill->delay();
        }
        return;
    }
    if (!plan(*refill, controller)) {
        state.finished = true;
        container::close(controller);
    }
}

// refill is a one-shot: enabling it opens the inventory, fills the hotbar, then it switches itself off
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    Refill* refill = module();
    std::lock_guard lock(state_mutex);
    if (refill == nullptr || player == 0) {
        state = {};
        return;
    }
    const auto now = Clock::now();
    if (!state.running) {
        if (!worth_running(*refill, player)) {
            refill->set_enabled(false);
            return;
        }
        state = {};
        state.running = true;
    }
    const bool screen_up = now - state.screen_ticked < kScreenGone;
    if (state.finished || (state.open_requested && !screen_up && now - state.requested_at > kOpenGrace)) {
        state = {};
        refill->set_enabled(false);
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
