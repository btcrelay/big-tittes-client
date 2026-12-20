#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/chestSteal/ChestSteal.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/world/Block.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::chest_steal {
namespace {

using client::feature::impl::misc::ChestSteal;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kContainerItems = "container_items";
constexpr int kMaxSlots = 54;
constexpr int kMaxRescans = 3;
constexpr int kInventorySlots = 36;
constexpr auto kScreenReady = std::chrono::milliseconds(150);
constexpr auto kClosedAfter = std::chrono::milliseconds(250);

struct State {
    void* controller = nullptr;
    Clock::time_point ticked_at{};
    Clock::time_point opened_at{};
    Clock::time_point clicked_at{};
    Clock::time_point acted_at{};
    std::vector<int> pending;
    int previous_slot = -1;
    bool queued = false;
    bool waiting_to_close = false;
    bool standard_chest = true;
    bool chest = false;
    int rescans = 0;
    double click_wait = 0.0;
    double action_wait = 0.0;
};

State state;

std::mt19937& engine() {
    static std::mt19937 generator{std::random_device{}()};
    return generator;
}

bool container_item(void* controller, int slot, sdk::actor::HeldItem& out) {
    return sdk::actor::read_stack(container::slot(controller, kContainerItems, slot), out) && out.count > 0 &&
        !out.name.empty() && out.name != "air";
}

bool harmful_splash(const sdk::actor::HeldItem& item) {
    if (item.name != "splash_potion") {
        return false;
    }
    static constexpr std::int16_t kHarmful[]{17, 18, 23, 24, 25, 26, 27, 34, 35, 42};
    return std::find(std::begin(kHarmful), std::end(kHarmful), item.aux) != std::end(kHarmful);
}

int material_tier(std::string_view name) {
    static constexpr std::pair<std::string_view, int> kTiers[]{{"wooden_", 1},  {"leather_", 1},   {"golden_", 2},
                                                               {"stone_", 3},   {"chainmail_", 3}, {"iron_", 4},
                                                               {"diamond_", 5}, {"netherite_", 6}};
    for (const auto& [prefix, tier] : kTiers) {
        if (name.starts_with(prefix)) {
            return tier;
        }
    }
    return 0;
}

std::string_view gear_kind(std::string_view name) {
    for (const std::string_view kind :
         {"_sword", "_axe", "_pickaxe", "_shovel", "_helmet", "_chestplate", "_leggings", "_boots"}) {
        if (name.ends_with(kind) && material_tier(name) > 0) {
            return kind;
        }
    }
    return {};
}

bool is_standard_title(std::string_view title) {
    std::string lower;
    for (const char c : title) {
        lower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }
    return lower.empty() || lower == "container.chest" || lower == "container.chestdouble" || lower == "chest" ||
        lower == "large chest";
}

// barrels, shulkers, hoppers and dispensers have container slots too; only a chest block's screen counts
// (chest, trapped and ender chests, the copper ones), names come as "tile.chest" or "minecraft:chest"
bool is_chest(void* controller, std::uintptr_t player) {
    std::array<int, 3> position{};
    if (!container::block_position(controller, position)) {
        return false;
    }
    std::string name = sdk::world::block_name(sdk::world::block_at(sdk::LocalPlayer::from_address(player), position[0], position[1], position[2]));
    for (const std::string_view prefix : {"tile.", "minecraft:"}) {
        if (name.starts_with(prefix)) {
            name.erase(0, prefix.size());
        }
    }
    return std::string_view(name).ends_with("chest");
}

bool inventory_full(sdk::Actor player) {
    for (int slot = 0; slot < kInventorySlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!sdk::actor::inventory_item(player, slot, item)) {
            return false;
        }
        if (item.count == 0 || item.name.empty() || item.name == "air") {
            return false;
        }
    }
    return true;
}

int travel_delay(int previous, int target) {
    if (previous < 0) {
        return 0;
    }
    const double distance = std::hypot(target % 9 - previous % 9, target / 9 - previous / 9);
    return distance < 3.0 ? 0 : static_cast<int>(distance * 30.0);
}

void reset() {
    const auto now = Clock::now();
    state.rescans = 0;
    state.clicked_at = now;
    state.acted_at = now;
    state.pending.clear();
    state.waiting_to_close = false;
    state.previous_slot = -1;
    state.queued = false;
}

void queue(const ChestSteal& steal, void* controller, std::uintptr_t player) {
    state.acted_at = Clock::now();
    state.clicked_at = state.acted_at;
    state.pending.clear();
    const std::string blacklist = steal.blacklisted();
    struct Best {
        std::string_view kind;
        int tier = 0;
        int slot = -1;
    };
    std::vector<Best> best;
    for (int slot = 0; slot < kMaxSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!container_item(controller, slot, item) || sdk::actor::item_matches(item, slot + 1, blacklist) ||
            harmful_splash(item)) {
            continue;
        }
        const std::string_view kind = gear_kind(item.name);
        if (!steal.best_only() || kind.empty()) {
            state.pending.push_back(slot);
            continue;
        }
        const int tier = material_tier(item.name);
        auto found = std::find_if(best.begin(), best.end(), [kind](const Best& entry) {
            return entry.kind == kind;
        });
        if (found == best.end()) {
            best.push_back({kind, tier, slot});
        } else if (tier > found->tier) {
            *found = {kind, tier, slot};
        }
    }
    if (steal.best_only()) {
        for (int slot = 0; slot < kInventorySlots; ++slot) {
            sdk::actor::HeldItem item;
            if (!sdk::actor::inventory_item(sdk::Actor::from_address(player), slot, item) || item.count == 0) {
                continue;
            }
            const std::string_view kind = gear_kind(item.name);
            auto found = std::find_if(best.begin(), best.end(), [kind](const Best& entry) {
                return entry.kind == kind;
            });
            if (!kind.empty() && found != best.end() && material_tier(item.name) >= found->tier) {
                found->slot = -1;
            }
        }
        for (const Best& entry : best) {
            if (entry.slot >= 0) {
                state.pending.push_back(entry.slot);
            }
        }
    }
    if (steal.shuffle()) {
        std::shuffle(state.pending.begin(), state.pending.end(), engine());
        const int from = state.previous_slot;
        std::stable_sort(state.pending.begin(), state.pending.end(), [from](int left, int right) {
            return travel_delay(from, left) < travel_delay(from, right);
        });
    }
    state.queued = true;
}

bool elapsed(Clock::time_point since, double milliseconds) {
    return Clock::now() - since >= std::chrono::duration<double, std::milli>(milliseconds);
}

void steal(void* controller) {
    auto* chest_steal = client::feature::Manager::instance().find<ChestSteal>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (chest_steal == nullptr || !chest_steal->is_enabled() || player == 0 ||
        !container::has_collection(controller, kContainerItems)) {
        return;
    }
    const auto now = Clock::now();
    const bool reopened = controller != state.controller || now - state.ticked_at > kClosedAfter;
    state.ticked_at = now;
    if (reopened) {
        state.controller = controller;
        state.opened_at = Clock::now();
        reset();
        state.standard_chest = is_standard_title(container::title(controller));
        state.chest = is_chest(controller, player);
    }
    if (!state.chest) {
        return;
    }
    if (!elapsed(state.opened_at, static_cast<double>(kScreenReady.count()))) {
        return;
    }
    if (state.waiting_to_close) {
        if (elapsed(state.clicked_at, state.click_wait) && elapsed(state.acted_at, state.action_wait)) {
            container::close(controller);
            reset();
            state.waiting_to_close = false;
            state.queued = true;
        }
        return;
    }
    if (chest_steal->check_menu() && !state.standard_chest) {
        reset();
        state.queued = true;
        return;
    }
    const auto begin_close = [chest_steal] {
        state.waiting_to_close = true;
        state.clicked_at = Clock::now();
        state.click_wait = chest_steal->click_delay() + 200.0;
        state.action_wait = chest_steal->click_delay() + 200.0;
    };
    if (!chest_steal->keep_open() && inventory_full(sdk::Actor::from_address(player))) {
        state.acted_at = Clock::now();
        begin_close();
        return;
    }
    if (!state.queued) {
        queue(*chest_steal, controller, player);
        state.click_wait = chest_steal->click_delay() +
            travel_delay(state.previous_slot, state.pending.empty() ? 0 : state.pending.front());
        state.action_wait = chest_steal->click_delay() + 100.0;
        return;
    }
    if (!state.pending.empty()) {
        const int slot = state.pending.front();
        if (!elapsed(state.clicked_at, state.click_wait) || !elapsed(state.acted_at, state.action_wait)) {
            return;
        }
        state.previous_slot = slot;
        sdk::actor::HeldItem item;
        if (container_item(controller, slot, item)) {
            container::take(controller, kContainerItems, slot);
        }
        state.clicked_at = Clock::now();
        state.pending.erase(state.pending.begin());
        const int next = state.pending.empty() ? slot : state.pending.front();
        state.click_wait = chest_steal->click_delay() + travel_delay(slot, next);
        state.action_wait = chest_steal->click_delay() + 100.0;
        return;
    }
    if (state.rescans < kMaxRescans && elapsed(state.clicked_at, state.click_wait)) {
        ++state.rescans;
        queue(*chest_steal, controller, player);
        if (!state.pending.empty()) {
            state.click_wait = chest_steal->click_delay() + travel_delay(state.previous_slot, state.pending.front());
            state.action_wait = chest_steal->click_delay() + 100.0;
            return;
        }
    }
    if (state.pending.empty() && (state.rescans >= kMaxRescans || elapsed(state.clicked_at, state.click_wait))) {
        if (!chest_steal->keep_open()) {
            begin_close();
        }
        state.previous_slot = -1;
    }
}

void install() {
    container::listen_tick(&steal);
}

void remove() {
    state = {};
}

}

const Registration registration{install, nullptr, remove};

}
