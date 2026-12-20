#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/screenView/Render.hpp"

#include "modules/Manager.hpp"
#include "modules/player/invCleaner/InvCleaner.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/ui/Control.hpp"
#include "engine/sdk/ui/Screen.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::inv_cleaner {
namespace {

using client::feature::impl::player::InvCleaner;
using Clock = std::chrono::steady_clock;

constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
using sdk::actor::kHotbarSlots;
constexpr int kSlots = 36;
constexpr int kArmorSlots = 4;
constexpr auto kScreenGone = std::chrono::milliseconds(250);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);
// bedrock enchantment ids
constexpr int kProtection = 0;
constexpr int kSharpness = 9;
constexpr int kFireAspect = 13;
constexpr int kUnbreaking = 17;
constexpr int kPower = 19;
constexpr int kPunch = 20;
constexpr int kFlame = 21;
constexpr int kInfinity = 22;
constexpr int kMending = 26;
// splash potions carrying slowness, harming, poison or weakness
constexpr std::int16_t kHarmful[]{17, 18, 23, 24, 25, 26, 27, 34, 35, 42};

// a slot of the player's own inventory: 0 to 8 the hotbar, 9 to 35 the rows, or a worn armour piece
struct Ref {
    bool worn = false;
    int index = -1;

    bool operator==(const Ref&) const = default;
};

struct Item {
    Ref ref;
    sdk::actor::HeldItem held;
    std::vector<std::pair<int, int>> enchants;
};

// one queued slot is two clicks, like the original: the pick up, then the drop outside the window
struct Step {
    int slot = -1;
    bool drop = false;
};

struct State {
    bool was_enabled = false;
    bool active = false;
    std::deque<Step> queue;
    bool opened = false;
    bool requested = false;
    Clock::time_point requested_at{};
    Clock::time_point screen_ticked{};
    Clock::time_point clicked_at{};
    double wait = 0.0;
};

std::mutex state_mutex;
State state;
std::atomic_bool hiding{false};

InvCleaner* module() {
    return client::feature::Manager::instance().enabled<InvCleaner>();
}

void set_hiding(bool hide) {
    if (hiding.exchange(hide) != hide) {
        rendering::set_game_input_held(hide);
    }
}

int level(const Item& item, int id) {
    for (const auto& [enchant, value] : item.enchants) {
        if (enchant == id) {
            return value;
        }
    }
    return 0;
}

int tier_damage(std::string_view name, int wood, int stone, int iron, int diamond, int netherite) {
    if (name.starts_with("wooden_") || name.starts_with("golden_")) {
        return wood;
    }
    if (name.starts_with("stone_")) {
        return stone;
    }
    if (name.starts_with("iron_")) {
        return iron;
    }
    if (name.starts_with("diamond_")) {
        return diamond;
    }
    return name.starts_with("netherite_") ? netherite : 0;
}

bool is_sword(std::string_view name) {
    return name.ends_with("_sword");
}

bool is_axe(std::string_view name) {
    return name.ends_with("_axe");
}

bool is_pickaxe(std::string_view name) {
    return name.ends_with("_pickaxe");
}

bool is_bow(std::string_view name) {
    return name == "bow";
}

// attack damage (bedrock values) plus sharpness at 1.25 a level, and a hundredth per fire aspect level for weapons
double weapon_score(const Item& item) {
    const std::string_view name = item.held.name;
    const int damage = is_sword(name) ? tier_damage(name, 5, 6, 7, 8, 9) : tier_damage(name, 4, 5, 6, 7, 8);
    return damage + 1.25 * level(item, kSharpness) + 0.01 * level(item, kFireAspect);
}

double tool_score(const Item& item) {
    return tier_damage(item.held.name, 3, 4, 5, 6, 7) + 1.25 * level(item, kSharpness);
}

double bow_score(const Item& item) {
    double score = 2.0;
    if (const int power = level(item, kPower); power > 0) {
        score += power * 0.5 + 0.5;
    }
    score += 0.1 * level(item, kPunch) + 0.1 * level(item, kFlame) + level(item, kInfinity) +
        0.1 * level(item, kMending) + 0.1 * level(item, kUnbreaking);
    return score;
}

// armour points plus what protection takes off a plain hit
double armor_score(const Item& item) {
    double score = std::floor(sdk::actor::armor_score(item.held.name));
    if (const int protection = level(item, kProtection); protection > 0) {
        score += std::floor((6.0 + protection * protection) / 3.0 * 0.75);
    }
    return score;
}

bool food(const sdk::actor::HeldItem& held) {
    return sdk::actor::item_matches(held, 0, "food") && held.name != "golden_apple" &&
        held.name != "enchanted_golden_apple";
}

bool negative_splash(const sdk::actor::HeldItem& held) {
    return held.name == "splash_potion" &&
        std::find(std::begin(kHarmful), std::end(kHarmful), held.aux) != std::end(kHarmful);
}

std::vector<Item> read_items(sdk::Actor player) {
    std::vector<Item> items;
    const auto self = sdk::entity::identifier_or(player, {}).raw;
    for (int piece = 0; piece < kArmorSlots; ++piece) {
        Item item{{true, piece}};
        if (sdk::actor::armor_item(player, piece, item.held) && item.held.count > 0 && !item.held.name.empty()) {
            item.enchants = sdk::actor::stack_enchants(targeting::armor_stack(player.address(), self, piece));
            items.push_back(std::move(item));
        }
    }
    for (int slot = 0; slot < kSlots; ++slot) {
        Item item{{false, slot}};
        if (sdk::actor::inventory_item(player, slot, item.held) && item.held.count > 0 && !item.held.name.empty() &&
            item.held.name != "air") {
            for (const int id :
                 {kProtection, kSharpness, kFireAspect, kUnbreaking, kPower, kPunch, kFlame, kInfinity, kMending}) {
                if (const int value = sdk::actor::enchant_level(player, slot, id); value > 0) {
                    item.enchants.emplace_back(id, value);
                }
            }
            items.push_back(std::move(item));
        }
    }
    return items;
}

// the java container's region order the best pick walks: hotbar, the top two rows, then armour and the bottom row
int region(const Ref& ref) {
    if (ref.worn) {
        return 3;
    }
    return ref.index < kHotbarSlots ? 0 : (ref.index < 18 ? 1 : (ref.index < 27 ? 2 : 3));
}

template <typename Match, typename Score>
std::optional<Ref> best_of(const std::vector<Item>& items, Match match, Score score) {
    std::vector<const Item*> ordered;
    for (const Item& item : items) {
        ordered.push_back(&item);
    }
    std::stable_sort(ordered.begin(), ordered.end(), [](const Item* left, const Item* right) {
        return region(left->ref) < region(right->ref);
    });
    std::optional<Ref> best;
    double best_score = 0.0;
    for (const Item* item : ordered) {
        if (!match(item->held.name)) {
            continue;
        }
        const double value = score(*item);
        if (!best || value > best_score) {
            best = item->ref;
            best_score = value;
        }
    }
    return best;
}

// the slots to throw out, in the java container's order (rows, then the hotbar); worn armour is never touched
std::vector<int> plan(const InvCleaner& cleaner, std::uintptr_t player) {
    const std::vector<Item> items = read_items(sdk::Actor::from_address(player));
    std::array<std::optional<Ref>, kArmorSlots> best_armor{};
    std::array<double, kArmorSlots> armor_best_score{};
    for (const Item& item : items) {
        const int piece = sdk::actor::armor_piece(item.held.name);
        if (piece < 0) {
            continue;
        }
        const double score = armor_score(item);
        if (!best_armor[static_cast<std::size_t>(piece)] || score > armor_best_score[static_cast<std::size_t>(piece)]) {
            best_armor[static_cast<std::size_t>(piece)] = item.ref;
            armor_best_score[static_cast<std::size_t>(piece)] = score;
        }
    }
    const auto best_sword = best_of(items, is_sword, weapon_score);
    const auto best_pickaxe = best_of(items, is_pickaxe, tool_score);
    const auto best_bow = best_of(items, is_bow, bow_score);
    const auto best_axe = best_of(items, is_axe, weapon_score);
    const std::string blacklist = cleaner.blacklisted();
    std::vector<int> remove;
    const auto consider = [&](const Item& item) {
        const std::string_view name = item.held.name;
        const int piece = sdk::actor::armor_piece(name);
        bool drop = piece >= 0 && best_armor[static_cast<std::size_t>(piece)] &&
            *best_armor[static_cast<std::size_t>(piece)] != item.ref;
        const bool not_best = cleaner.best_items() &&
            ((is_bow(name) && best_bow != item.ref) || (is_pickaxe(name) && best_pickaxe != item.ref) ||
             (is_sword(name) && best_sword != item.ref) || (is_axe(name) && best_axe != item.ref));
        const int list_slot = item.ref.index < kHotbarSlots ? item.ref.index + 1 : 0;
        drop = drop || sdk::actor::item_matches(item.held, list_slot, blacklist) || not_best ||
            (cleaner.remove_food() && food(item.held)) ||
            (cleaner.remove_negative_potions() && negative_splash(item.held));
        if (drop) {
            remove.push_back(item.ref.index);
        }
    };
    for (const bool rows : {true, false}) {
        for (const Item& item : items) {
            if (!item.ref.worn && (item.ref.index >= kHotbarSlots) == rows) {
                consider(item);
            }
        }
    }
    return remove;
}

void queue(const std::vector<int>& slots) {
    for (const int slot : slots) {
        if (std::none_of(state.queue.begin(), state.queue.end(), [slot](const Step& step) {
                return step.slot == slot;
            })) {
            state.queue.push_back({slot, false});
            state.queue.push_back({slot, true});
            state.active = true;
        }
    }
}

void close_screen(void* controller) {
    container::close(controller);
    state.opened = false;
    state.requested = false;
    set_hiding(false);
}

void finish(InvCleaner& cleaner, void* controller) {
    state.active = false;
    state.queue.clear();
    if (cleaner.on_key()) {
        if (cleaner.open_inventory() || state.opened) {
            close_screen(controller);
        }
        cleaner.set_enabled(false);
    } else if (state.opened) {
        close_screen(controller);
    }
}

void on_screen(void* controller) {
    InvCleaner* cleaner = module();
    if (cleaner == nullptr || !container::is_inventory(controller)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    state.screen_ticked = Clock::now();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (player == 0) {
        return;
    }
    const bool creative = sdk::actor::is_creative(sdk::Actor::from_address(player));
    if (!cleaner->on_key() && cleaner->inventory_only() && creative) {
        return;
    }
    if (!state.active) {
        queue(plan(*cleaner, player));
        if (!state.active) {
            finish(*cleaner, controller);
        }
        return;
    }
    if (!state.queue.empty()) {
        if (Clock::now() - state.clicked_at >= std::chrono::duration<double, std::milli>(state.wait)) {
            const Step step = state.queue.front();
            state.queue.pop_front();
            if (step.drop) {
                container::drop(controller, step.slot < kHotbarSlots ? kHotbarItems : kInventoryItems,
                                step.slot < kHotbarSlots ? step.slot : step.slot - kHotbarSlots);
            }
            state.clicked_at = Clock::now();
            state.wait = cleaner->delay();
        }
        return;
    }
    finish(*cleaner, controller);
    if (creative && cleaner->on_key()) {
        cleaner->set_enabled(false);
    }
}

bool open(std::uintptr_t player, bool hidden) {
    if (!sdk::ui::open_inventory(sdk::LocalPlayer::from_address(player))) {
        return false;
    }
    state.requested = true;
    state.opened = true;
    state.requested_at = Clock::now();
    set_hiding(hidden);
    return true;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    InvCleaner* cleaner = module();
    std::lock_guard lock(state_mutex);
    if (cleaner == nullptr || player == 0) {
        if (hiding.load()) {
            set_hiding(false);
        }
        state = {};
        return;
    }
    const auto now = Clock::now();
    if (!state.was_enabled) {
        state = {};
        state.was_enabled = true;
    }
    const bool screen_up = now - state.screen_ticked < kScreenGone;
    if (state.requested && !screen_up && now - state.requested_at > kOpenGrace) {
        // an inventory we asked for that never came, or was closed under us
        state.requested = false;
        state.opened = false;
        set_hiding(false);
        if (cleaner->on_key()) {
            cleaner->set_enabled(false);
        }
        return;
    }
    if (screen_up || state.requested || rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return;
    }
    // an on-key run whose inventory was closed under it is over
    if (state.active && cleaner->on_key()) {
        state = {};
        cleaner->set_enabled(false);
        return;
    }
    if (cleaner->on_key()) {
        if (cleaner->open_inventory()) {
            open(player, false);
            return;
        }
        // no inventory on screen: bedrock only moves items through one, so it opens unseen
        if (!plan(*cleaner, player).empty()) {
            open(player, true);
        } else {
            cleaner->set_enabled(false);
        }
        return;
    }
    if (cleaner->inventory_only() || plan(*cleaner, player).empty()) {
        return;
    }
    open(player, true);
}

bool hide_view(std::uintptr_t view) {
    if (!hiding.load()) {
        return false;
    }
    const std::string name = sdk::ui::screen_name(view);
    return name != "hud_screen" && name != "gui_hotbar_grid_item";
}

void install() {
    container::listen_tick(&on_screen);
    local_player::listen_turn(&on_turn);
    screen_view::hide_render(&hide_view);
}

void remove() {
    std::lock_guard lock(state_mutex);
    if (hiding.load()) {
        set_hiding(false);
    }
    state = {};
}

}

const Registration registration{install, nullptr, remove};

}
