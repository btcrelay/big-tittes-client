#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/reach/Reach.hpp"
#include "modules/combat/triggerbot/Triggerbot.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/Overlay.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "engine/sdk/actor/View.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <random>

namespace bigtittes::engine::hook::impl::triggerbot {
namespace {

using client::feature::impl::combat::Triggerbot;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
using namespace sdk::entity::component;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr float kEyeHeight = sdk::actor::kEyeHeight;
constexpr float kHalfWidth = 0.3F;
constexpr float kHeight = 1.8F;
constexpr float kVanillaReach = 3.0F;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kSelectGrace = std::chrono::milliseconds(1000);

struct State {
    Clock::time_point ticked_at{};
    Clock::time_point attacked_at{};
    double attack_delay_ticks = 0.0;
    bool release_pending = false;
    bool mouse_down = false;
    bool physical_was_down = false;
    bool miss_pending = false;
    std::uint32_t mouse_over_target = 0;
    Clock::time_point mouse_over_since{};
    double mouse_over_delay = 0.0;
    std::uint32_t select_target = 0;
    bool waiting_first_hit = false;
    bool grace_active = false;
    Clock::time_point grace_since{};
    std::uint32_t knockbacks_seen = 0;
};

State state;

std::mt19937& engine() {
    std::mt19937& generator = logic::random_engine();
    return generator;
}

bool roll(double percent) {
    return percent > 0.0 && std::uniform_int_distribution<int>(0, 99)(engine()) < static_cast<int>(percent);
}

void click(bool down) {
    platform::input::send(platform::input::Action::attack, down);
}

float reach_distance() {
    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    return reach != nullptr && reach->is_enabled() ? static_cast<float>(reach->maximum_range()) : kVanillaReach;
}

bool ray_hits_box(const float* origin, const float* direction, const float* low, const float* high, float limit) {
    float enter = 0.0F;
    float leave = limit;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-6F) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return false;
            }
            continue;
        }
        float near_hit = (low[axis] - origin[axis]) / direction[axis];
        float far_hit = (high[axis] - origin[axis]) / direction[axis];
        if (near_hit > far_hit) {
            std::swap(near_hit, far_hit);
        }
        enter = std::max(enter, near_hit);
        leave = std::min(leave, far_hit);
        if (enter > leave) {
            return false;
        }
    }
    return true;
}

std::uint32_t crosshair_target(const Triggerbot& bot, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    float eye[3]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_ref, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_ref, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return 0;
    }
    const float pitch = rotation[0] / kRadians;
    const float yaw = rotation[1] / kRadians;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const float limit = reach_distance();
    const auto self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;

    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier != self && ray_hits_box(eye, look, target.low, target.high, limit) &&
            targeting::allowed(player, target, bot.target_filter(), eye)) {
            return target.identifier;
        }
    }
    return 0;
}

bool will_crit(sdk::Actor player) {
    if (sdk::entity::has_component(player, kOnGround)) {
        return true;
    }
    float motion[3]{};
    const auto state = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    return state && sdk::entity::read_floats(state + kStateVectorDelta, motion, 3) && motion[1] < 0.0F;
}

void reset_mouse_over() {
    state.mouse_over_target = 0;
    state.mouse_over_delay = 0.0;
    state.mouse_over_since = Clock::now();
}

void reset_select() {
    state.select_target = 0;
    state.waiting_first_hit = false;
    state.grace_active = false;
}

void update_select_grace(const Triggerbot& bot) {
    if (!bot.select_first_hit() || state.select_target == 0) {
        return;
    }
    if (!state.grace_active) {
        state.grace_active = true;
        state.grace_since = Clock::now();
        return;
    }
    if (Clock::now() - state.grace_since >= kSelectGrace) {
        reset_select();
    }
}

bool select_ready(const Triggerbot& bot, std::uint32_t target, bool just_hurt) {
    if (!bot.select_first_hit()) {
        reset_select();
        return true;
    }
    if (state.select_target != target) {
        state.select_target = target;
        state.waiting_first_hit = true;
    }
    state.grace_active = false;
    if (state.waiting_first_hit && just_hurt) {
        state.waiting_first_hit = false;
    }
    return !state.waiting_first_hit;
}

bool mouse_over_ready(const Triggerbot& bot, std::uint32_t target) {
    if (state.mouse_over_target != target) {
        state.mouse_over_target = target;
        state.mouse_over_delay = bot.mouse_over_delay();
        state.mouse_over_since = Clock::now();
    }
    return Clock::now() - state.mouse_over_since >= std::chrono::duration<double, std::milli>(state.mouse_over_delay);
}

bool attack_ready() {
    return Clock::now() - state.attacked_at >=
        std::chrono::duration<double, std::milli>(state.attack_delay_ticks * 50.0);
}

void attack(const Triggerbot& bot) {
    click(true);
    state.release_pending = true;
    state.attacked_at = Clock::now();
    state.attack_delay_ticks = std::max(0.0, bot.extra_delay_ticks());
}

void release() {
    if (state.release_pending) {
        click(false);
        state.release_pending = false;
    }
}

void handle_press(const Triggerbot& bot, std::uintptr_t player) {
    const bool physical = platform::input::down(platform::input::Action::attack) && !state.release_pending;
    const bool pressed = physical && !state.physical_was_down;
    state.physical_was_down = physical;
    if (bot.require_mouse_down() && !physical && state.mouse_down) {
        state.mouse_down = false;
        reset_select();
    }
    if (!pressed) {
        return;
    }
    if (bot.require_mouse_down() && !state.mouse_down) {
        state.mouse_down = true;
        return;
    }
    state.miss_pending = crosshair_target(bot, player) != 0 && roll(bot.target_miss_chance());
}

void tick() {
    auto* bot = client::feature::Manager::instance().find<Triggerbot>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (bot == nullptr || !bot->is_enabled() || player == 0 || rendering::is_menu_visible() ||
        !rendering::is_game_cursor_locked()) {
        release();
        state.mouse_down = false;
        reset_mouse_over();
        reset_select();
        return;
    }
    handle_press(*bot, player);
    const auto now = Clock::now();
    if (now - state.ticked_at < kTick) {
        return;
    }
    state.ticked_at = now;

    const std::uint32_t knockbacks = sdk::actor::local_knockbacks();
    const bool just_hurt = knockbacks != state.knockbacks_seen;
    state.knockbacks_seen = knockbacks;
    if (bot->select_first_hit() && state.waiting_first_hit && state.select_target != 0 && just_hurt) {
        state.waiting_first_hit = false;
    }
    if (state.release_pending) {
        release();
        return;
    }
    if ((bot->require_mouse_down() && !state.mouse_down) || (bot->air_crits() && !will_crit(sdk::Actor::from_address(player))) ||
        (bot->limit_to_items() && !sdk::actor::held_matches(sdk::Actor::from_address(player), bot->allowed_items()))) {
        return;
    }
    const bool early = roll(bot->early_hit_chance());
    const bool ready = early || attack_ready();
    const std::uint32_t target = crosshair_target(*bot, player);
    if (target != 0) {
        if (select_ready(*bot, target, just_hurt) && mouse_over_ready(*bot, target) && ready) {
            attack(*bot);
        }
        return;
    }
    reset_mouse_over();
    update_select_grace(*bot);
    if (state.miss_pending && (!bot->select_first_hit() || state.select_target == 0 || !state.waiting_first_hit) &&
        ready) {
        attack(*bot);
        state.miss_pending = false;
    }
}

void install() {
}

}

const Registration registration{install, tick, release};

}
