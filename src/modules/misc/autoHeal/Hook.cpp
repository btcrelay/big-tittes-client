#include "engine/hook/Manager.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/container/Screen.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/screenView/Render.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/autoHeal/AutoHeal.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Effects.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/ui/Control.hpp"
#include "engine/sdk/ui/Screen.hpp"
#include "platform/Input.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::impl::auto_heal {
namespace {

using client::feature::impl::misc::AutoHeal;
using Clock = std::chrono::steady_clock;
using platform::input::Action;

constexpr std::string_view kInventoryItems = "inventory_items";
constexpr std::string_view kHotbarItems = "hotbar_items";
using sdk::actor::kHotbarSlots;
constexpr int kInventorySlots = 27;
constexpr std::int16_t kHealing[]{21, 22};
constexpr std::int16_t kSpeed[]{14, 15, 16};
constexpr std::int16_t kRegeneration[]{28, 29, 30};
constexpr float kPotionPitch = 88.99F;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kKeyHold = std::chrono::milliseconds(51);
constexpr auto kScreenGone = std::chrono::milliseconds(250);
constexpr auto kOpenGrace = std::chrono::milliseconds(1500);
using sdk::entity::component::kOnGround;

enum class Phase { idle, release_held, press, release, swap_back };

struct LegitUse {
    Phase phase = Phase::idle;
    int slot = -1;
    int previous = -1;
    bool released_held = false;
    Clock::time_point next{};
};

struct State {
    Clock::time_point ticked_at{};
    Clock::time_point used_at{};
    LegitUse legit;
    // silent use: the slot to go back to once the press went out
    int silent_back = -1;
    // potions: armed for the auth packet, then thrown the tick after
    int potion_slot = -1;
    int potion_step = 0;
    // inventory work (bowls, replace): opened by us, moves done in the screen's ticks
    bool opened = false;
    bool closing = false;
    Clock::time_point opened_at{};
    Clock::time_point screen_ticked{};
    Clock::time_point clicked_at{};
    std::optional<container::Move> potion_move;
};

std::mutex state_mutex;
State state;
std::atomic_bool force_pitch{false};
std::atomic_bool hiding{false};

AutoHeal* module() {
    return client::feature::Manager::instance().enabled<AutoHeal>();
}

template <std::size_t N>
bool one_of(std::int16_t aux, const std::int16_t (&values)[N]) {
    for (const std::int16_t value : values) {
        if (aux == value) {
            return true;
        }
    }
    return false;
}

void set_hiding(bool hide) {
    if (hiding.exchange(hide) != hide) {
        rendering::set_game_input_held(hide);
    }
}

bool healing_item(const AutoHeal& heal, const sdk::actor::HeldItem& item, int slot) {
    if (item.count == 0 || item.name.empty()) {
        return false;
    }
    if (heal.soup() && sdk::actor::item_matches(item, slot + 1, heal.soup_items())) {
        return true;
    }
    return heal.custom_items() && sdk::actor::item_matches(item, slot + 1, heal.healing_items());
}

bool has_effect(sdk::Actor player, sdk::actor::Effect effect) {
    return sdk::actor::effect(player, effect).has_value();
}

bool healing_potion(const AutoHeal& heal, std::uintptr_t player, const sdk::actor::HeldItem& item, float health) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (item.count == 0 || item.name != "splash_potion") {
        return false;
    }
    const bool below = health <= static_cast<float>(heal.health());
    if (one_of(item.aux, kHealing) && below) {
        return true;
    }
    if (one_of(item.aux, kSpeed) && heal.speed() && !has_effect(player_ref, sdk::actor::Effect::speed)) {
        return true;
    }
    return one_of(item.aux, kRegeneration) && heal.regen() && below &&
        !has_effect(player_ref, sdk::actor::Effect::regeneration);
}

bool hotbar(sdk::Actor player, int slot, sdk::actor::HeldItem& item) {
    return sdk::actor::hotbar_item(player, slot, item) && item.count > 0 && !item.name.empty() && item.name != "air";
}

bool inventory(sdk::Actor player, int slot, sdk::actor::HeldItem& item) {
    return sdk::actor::inventory_item(player, kHotbarSlots + slot, item) && item.count > 0 && !item.name.empty() &&
        item.name != "air";
}

// the inventory first, then the hotbar, like the java container's slot order. the first potion found is the one:
// without Replace nothing is thrown, otherwise it's moved into the refill slot (and thrown once it's there)
int potion_slot(const AutoHeal& heal, std::uintptr_t player, float health) {
    const auto player_ref = sdk::Actor::from_address(player);
    sdk::actor::HeldItem item;
    const int refill = heal.refill_slot();
    for (int slot = 0; slot < kInventorySlots + kHotbarSlots; ++slot) {
        const bool in_hotbar = slot >= kInventorySlots;
        const int index = in_hotbar ? slot - kInventorySlots : slot;
        if (!(in_hotbar ? hotbar(player_ref, index, item) : inventory(player_ref, index, item)) ||
            !healing_potion(heal, player, item, health)) {
            continue;
        }
        if (!heal.replace()) {
            return -1;
        }
        if (in_hotbar && index == refill) {
            return refill;
        }
        state.potion_move = container::Move{in_hotbar ? kHotbarItems : kInventoryItems, index, kHotbarItems, refill};
        return -1;
    }
    return -1;
}

// the next inventory click the bowls or Replace want, read from the open screen
std::optional<container::Move> plan_move(const AutoHeal& heal, void* controller) {
    if (state.potion_move) {
        const auto move = *state.potion_move;
        state.potion_move.reset();
        return move;
    }
    sdk::actor::HeldItem item;
    if (heal.soup() && heal.bowl_mode() == AutoHeal::BowlMode::stack) {
        sdk::actor::HeldItem stack;
        const bool stacked =
            container::read_item(controller, kInventoryItems, heal.bowl_slot(), stack) && stack.name == "bowl";
        for (int slot = 0; slot < kInventorySlots + kHotbarSlots; ++slot) {
            const bool in_hotbar = slot >= kInventorySlots;
            const int index = in_hotbar ? slot - kInventorySlots : slot;
            const std::string_view collection = in_hotbar ? kHotbarItems : kInventoryItems;
            if (!container::read_item(controller, collection, index, item) || item.name != "bowl" ||
                (!in_hotbar && index == heal.bowl_slot())) {
                continue;
            }
            if (!stacked) {
                return container::Move{collection, index, kInventoryItems, heal.bowl_slot()};
            }
            if (in_hotbar) {
                return container::Move{collection, index};
            }
        }
    }
    if (heal.replace()) {
        for (int slot = 0; slot < kInventorySlots; ++slot) {
            if (!container::read_item(controller, kInventoryItems, slot, item) || !healing_item(heal, item, -1)) {
                continue;
            }
            for (int target = 0; target < kHotbarSlots; ++target) {
                sdk::actor::HeldItem occupant;
                if (!container::read_item(controller, kHotbarItems, target, occupant)) {
                    return container::Move{kInventoryItems, slot, kHotbarItems, target};
                }
            }
        }
    }
    return std::nullopt;
}

// whether the inventory needs opening for bowls or Replace, from the player's own inventory
bool wants_inventory(const AutoHeal& heal, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (state.potion_move) {
        return true;
    }
    sdk::actor::HeldItem item;
    if (heal.soup() && heal.bowl_mode() == AutoHeal::BowlMode::stack) {
        sdk::actor::HeldItem stack;
        const bool stacked = inventory(player_ref, heal.bowl_slot(), stack) && stack.name == "bowl";
        for (int slot = 0; slot < kHotbarSlots; ++slot) {
            if (hotbar(player_ref, slot, item) && item.name == "bowl") {
                return true;
            }
        }
        for (int slot = 0; slot < kInventorySlots && !stacked; ++slot) {
            if (slot != heal.bowl_slot() && inventory(player_ref, slot, item) && item.name == "bowl") {
                return true;
            }
        }
    }
    if (heal.soup() && heal.bowl_mode() == AutoHeal::BowlMode::throw_bowls) {
        for (int slot = 0; slot < kHotbarSlots; ++slot) {
            if (hotbar(player_ref, slot, item) && item.name == "bowl") {
                return true;
            }
        }
        for (int slot = 0; slot < kInventorySlots; ++slot) {
            if (inventory(player_ref, slot, item) && item.name == "bowl") {
                return true;
            }
        }
    }
    if (heal.replace()) {
        bool empty_hotbar = false;
        for (int slot = 0; slot < kHotbarSlots; ++slot) {
            empty_hotbar = empty_hotbar || !hotbar(player_ref, slot, item);
        }
        for (int slot = 0; slot < kInventorySlots && empty_hotbar; ++slot) {
            if (inventory(player_ref, slot, item) && healing_item(heal, item, -1)) {
                return true;
            }
        }
    }
    return false;
}

void finish_inventory(void* controller) {
    container::close(controller);
    state.opened = false;
    state.closing = true;
    set_hiding(false);
}

void on_screen(void* controller) {
    AutoHeal* heal = module();
    if (heal == nullptr || !container::is_inventory(controller)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    state.screen_ticked = Clock::now();
    if (!state.opened || state.legit.phase != Phase::idle) {
        return;
    }
    if (Clock::now() - state.clicked_at < kTick) {
        return;
    }
    // Throw: one bowl stack out of the screen per click, the inventory first then the hotbar
    if (heal->soup() && heal->bowl_mode() == AutoHeal::BowlMode::throw_bowls) {
        sdk::actor::HeldItem item;
        for (int slot = 0; slot < kInventorySlots + kHotbarSlots; ++slot) {
            const bool in_hotbar = slot >= kInventorySlots;
            const int index = in_hotbar ? slot - kInventorySlots : slot;
            const std::string_view collection = in_hotbar ? kHotbarItems : kInventoryItems;
            if (container::read_item(controller, collection, index, item) && item.name == "bowl") {
                container::drop(controller, collection, index);
                state.clicked_at = Clock::now();
                return;
            }
        }
    }
    if (const auto move = plan_move(*heal, controller)) {
        container::perform(controller, *move);
        state.clicked_at = Clock::now();
        return;
    }
    finish_inventory(controller);
}

void start_legit(sdk::Actor player, int slot) {
    state.legit = {Phase::release_held, slot, sdk::actor::selected_slot(player), false, Clock::now()};
}

// select, let go of a held use, press use for a tick, wait the swap delay, select back
void step_legit(const AutoHeal& heal, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    LegitUse& use = state.legit;
    const auto now = Clock::now();
    if (now < use.next) {
        return;
    }
    switch (use.phase) {
    case Phase::release_held:
        sdk::actor::select_slot(player_ref, use.slot);
        if (platform::input::held(Action::use)) {
            platform::input::send(Action::use, false);
            use.released_held = true;
            use.next = now + kKeyHold;
        }
        use.phase = Phase::press;
        break;
    case Phase::press:
        platform::input::send(Action::use, true);
        use.next = now + kKeyHold;
        use.phase = Phase::release;
        break;
    case Phase::release: {
        platform::input::send(Action::use, false);
        const double wait = std::max(heal.swap_delay() + (use.released_held ? -35.0 : 0.0), 0.0);
        use.next = now + std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(wait));
        use.phase = Phase::swap_back;
        break;
    }
    case Phase::swap_back:
        sdk::actor::select_slot(player_ref, use.previous);
        if (platform::input::held(Action::use)) {
            platform::input::send(Action::use, true);
        }
        use = {};
        break;
    case Phase::idle:
        break;
    }
}

void heal_tick(const AutoHeal& heal, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    const auto now = Clock::now();
    const auto value = sdk::actor::attribute(player_ref, sdk::actor::Attribute::health);
    if (!value) {
        return;
    }
    const float health = value->current;
    const bool timer = now - state.used_at >= std::chrono::duration<double, std::milli>(heal.delay());

    // potions, silent only: armed this tick (the auth packet looks down), thrown the next
    if (heal.potions()) {
        if (state.potion_step == 1) {
            sdk::actor::select_slot(player_ref, state.potion_slot);
            platform::input::send(Action::use, true);
            state.potion_step = 2;
            return;
        }
        if (state.potion_step == 2) {
            platform::input::send(Action::use, false);
            sdk::actor::select_slot(player_ref, state.silent_back);
            state.silent_back = -1;
            state.potion_step = 0;
            state.potion_slot = -1;
            state.used_at = now;
            force_pitch = false;
            return;
        }
        const float threshold = static_cast<float>(heal.health());
        const bool needs =
            ((health <= threshold && (!heal.regen() || !has_effect(player_ref, sdk::actor::Effect::regeneration))) ||
             (heal.speed() && !has_effect(player_ref, sdk::actor::Effect::speed)) ||
             (heal.resistance() && !has_effect(player_ref, sdk::actor::Effect::resistance))) &&
            sdk::entity::has_component(player_ref, kOnGround);
        const int slot = potion_slot(heal, player, health);
        if (slot != -1 && needs && timer) {
            state.potion_slot = slot;
            state.silent_back = sdk::actor::selected_slot(player_ref);
            state.potion_step = 1;
            force_pitch = true;
            return;
        }
    }

    if (state.silent_back != -1) {
        platform::input::send(Action::use, false);
        sdk::actor::select_slot(player_ref, state.silent_back);
        state.silent_back = -1;
    }
    const auto max = std::max(value->max, 1.0F);
    const bool low = health / max <= static_cast<float>(heal.health()) / 20.0F;
    if (!low || !timer) {
        return;
    }
    sdk::actor::HeldItem item;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (!hotbar(player_ref, slot, item) || !healing_item(heal, item, slot)) {
            continue;
        }
        if (heal.mode() == AutoHeal::UseMode::legit) {
            start_legit(player_ref, slot);
        } else {
            state.silent_back = sdk::actor::selected_slot(player_ref);
            sdk::actor::select_slot(player_ref, slot);
            platform::input::send(Action::use, true);
        }
        state.used_at = now;
        return;
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    AutoHeal* heal = module();
    std::lock_guard lock(state_mutex);
    if (heal == nullptr || player == 0) {
        if (state.opened || hiding.load()) {
            set_hiding(false);
        }
        force_pitch = false;
        state = {};
        return;
    }
    const auto now = Clock::now();
    if (state.legit.phase != Phase::idle) {
        step_legit(*heal, player);
        return;
    }
    if (now - state.ticked_at < kTick) {
        return;
    }
    state.ticked_at = now;
    const bool screen_up = now - state.screen_ticked < kScreenGone;
    if (state.closing && !screen_up) {
        state.closing = false;
    }
    // an inventory we opened that never showed up, or went away under us
    if (state.opened && !screen_up && now - state.opened_at > kOpenGrace) {
        state.opened = false;
        set_hiding(false);
    }
    if (state.opened || state.closing) {
        return;
    }
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked()) {
        return;
    }
    heal_tick(*heal, player);
    if (state.legit.phase == Phase::idle && state.silent_back == -1 && state.potion_step == 0 &&
        wants_inventory(*heal, player) && sdk::ui::open_inventory(local_player_ref)) {
        state.opened = true;
        state.opened_at = now;
        set_hiding(heal->mode() == AutoHeal::UseMode::silent);
    }
}

// the throw goes out looking at the ground
void on_auth(std::uintptr_t packet) {
    if (force_pitch.load() && packet != 0) {
        sdk::entity::write_bytes(packet + auth_input::rotation, &kPotionPitch, sizeof(kPotionPitch));
    }
}

// a silent open keeps drawing the hud and the hotbar, the inventory itself never shows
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
    auth_input::listen_write(&on_auth);
    screen_view::hide_render(&hide_view);
}

void remove() {
    std::lock_guard lock(state_mutex);
    if (hiding.load()) {
        set_hiding(false);
    }
    force_pitch = false;
    state = {};
}

}

const Registration registration{install, nullptr, remove};

}
