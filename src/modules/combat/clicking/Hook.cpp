#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"
#include "modules/combat/hitSelect/Hook.hpp"
#include "modules/combat/clicking/ClickTiming.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/clicking/AutoClicker.hpp"
#include "modules/combat/reach/Reach.hpp"
#include "modules/combat/clicking/RightClicker.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "rendering/Overlay.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <deque>
#include <mutex>
#include <random>
#include <thread>

namespace bigtittes::engine::hook::impl::auto_clicker {
namespace {

using client::feature::impl::combat::AutoClicker;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr float kVanillaReach = 3.0F;
constexpr float kBlockReach = 5.0F;
constexpr float kRayStep = 0.05F;
constexpr float kMouseDegrees = 0.15F;
constexpr float kDefaultSensitivity = 0.5F;
constexpr long long kActivationDelay = 50;
constexpr auto kGameTick = std::chrono::milliseconds(50);

std::atomic_bool running = false;
std::atomic_bool game_ready = false;
std::atomic_bool hovering_entity = false;
std::atomic_bool blocked = false;
std::atomic_bool left_item_ok = true;
std::atomic_bool right_item_ok = true;
std::thread worker;
std::thread right_worker;

std::mutex engine_mutex;
ClickEngine engine;
ClickEngine right_engine;

bool breaking = false;
bool block_attack_held = false;
Clock::time_point break_timer = Clock::now();
Clock::time_point jitter_tick{};

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

AutoClicker* module() {
    return client::feature::Manager::instance().find<AutoClicker>();
}

bool activation_held(const AutoClicker& clicker) {
    return clicker.hold_to_click() ? platform::input::held(platform::input::Action::attack) : game_ready.load();
}

void sleep_for(long long milliseconds) {
    if (milliseconds > 0) {
        std::this_thread::sleep_for(std::chrono::milliseconds(milliseconds));
    }
}

void run_click_cycle() {
    static bool activation_was_held = false;
    static long long activation_start = 0;
    AutoClicker* clicker = module();
    if (clicker == nullptr || !clicker->is_enabled() || !game_ready || blocked) {
        return;
    }
    if (!activation_held(*clicker)) {
        activation_was_held = false;
        return;
    }
    if (!activation_was_held) {
        activation_was_held = true;
        activation_start = now_ms();
    }
    if (now_ms() - activation_start < kActivationDelay) {
        return;
    }
    long long delay = 0;
    {
        std::lock_guard lock(engine_mutex);
        delay =
            engine.next_delay(clicker->minimum_cps(), clicker->maximum_cps(), clicker->randomization(), now_ms()) - 5;
    }
    if (delay - 50 <= 0) {
        delay = 45;
    }
    const double scale = static_cast<double>(100 - std::min(delay, 99LL) + 45) / 100.0;
    const double hold_bias = 40.0 * scale;
    std::mt19937& random = logic::random_engine();
    const auto signed_roll = static_cast<std::int32_t>(random());
    const double release_fraction = (static_cast<double>(30 + signed_roll % 10) + hold_bias) / 100.0;
    const auto hold = static_cast<long long>(static_cast<double>(delay) * (1.0 - release_fraction));
    const auto release = static_cast<long long>(static_cast<double>(delay) * release_fraction);
    if (!activation_held(*clicker)) {
        activation_was_held = false;
        return;
    }
    if (!left_item_ok) {
        return;
    }
    if (clicker->trigger_mode() && !hovering_entity) {
        return;
    }
    if (!game_ready || hit_select::paused()) {
        return;
    }
    platform::input::send(platform::input::Action::attack, true);
    if (clicker->jitter()) {
        std::lock_guard lock(engine_mutex);
        engine.generate_jitter();
    }
    sleep_for(hold);
    platform::input::send(platform::input::Action::attack, false);
    sleep_for(release);
}

void run_right_cycle() {
    static bool activation_was_held = false;
    static long long activation_start = 0;
    auto* clicker = client::feature::Manager::instance().find<client::feature::impl::combat::RightClicker>();
    if (clicker == nullptr || !clicker->is_enabled() || !game_ready) {
        return;
    }
    if (!platform::input::held(platform::input::Action::use)) {
        activation_was_held = false;
        return;
    }
    if (!activation_was_held) {
        activation_was_held = true;
        activation_start = now_ms();
    }
    if (now_ms() - activation_start < kActivationDelay + static_cast<long long>(clicker->start_delay())) {
        return;
    }
    long long delay = 0;
    {
        std::lock_guard lock(engine_mutex);
        delay = right_engine.next_delay(clicker->minimum_cps(), clicker->maximum_cps(), clicker->randomization(),
                                        now_ms()) -
            5;
    }
    if (delay - 50 <= 0) {
        delay = 45;
    }
    const double scale = static_cast<double>(100 - std::min(delay, 99LL) + 45) / 100.0;
    std::mt19937& random = logic::random_engine();
    const auto signed_roll = static_cast<std::int32_t>(random());
    const double release_fraction = (static_cast<double>(30 + signed_roll % 10) + 40.0 * scale) / 100.0;
    const auto hold = static_cast<long long>(static_cast<double>(delay) * (1.0 - release_fraction));
    const auto release = static_cast<long long>(static_cast<double>(delay) * release_fraction);
    if (!platform::input::held(platform::input::Action::use)) {
        activation_was_held = false;
        return;
    }
    if (!game_ready || !right_item_ok) {
        return;
    }
    platform::input::send(platform::input::Action::use, true);
    if (clicker->jitter()) {
        std::lock_guard lock(engine_mutex);
        right_engine.generate_jitter();
    }
    sleep_for(hold);
    platform::input::send(platform::input::Action::use, false);
    sleep_for(release);
}

void run_right_worker() {
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        run_right_cycle();
    }
}

void run_worker() {
    while (running) {
        std::this_thread::sleep_for(std::chrono::milliseconds(5));
        run_click_cycle();
    }
}

bool ray_hits_box(const float* origin, const float* direction, const float* low, const float* high, float limit,
                  float& hit) {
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
    hit = enter;
    return true;
}

float entity_reach() {
    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    return reach != nullptr && reach->is_enabled() ? static_cast<float>(reach->maximum_range()) : kVanillaReach;
}

void scan_crosshair(sdk::Actor player, bool& entity, bool& block) {
    entity = false;
    block = false;
    float eye[3]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return;
    }
    const float pitch = rotation[0] / kRadians;
    const float yaw = rotation[1] / kRadians;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const auto self = sdk::entity::identifier_or(player, {}).raw;

    float closest_entity = 1.0e9F;
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player.address(), targets);
    for (std::size_t index = 0; index < count; ++index) {
        float hit = 0.0F;
        if (targets[index].identifier != self &&
            ray_hits_box(eye, look, targets[index].low, targets[index].high, entity_reach(), hit)) {
            closest_entity = std::min(closest_entity, hit);
        }
    }
    entity = closest_entity < 1.0e9F;
    const float limit = std::min(kBlockReach, closest_entity);
    const sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(player.address()));
    for (float travelled = kRayStep; travelled < limit; travelled += kRayStep) {
        if (sdk::world::solid_at(reader, static_cast<int>(std::floor(eye[0] + look[0] * travelled)),
                                 static_cast<int>(std::floor(eye[1] + look[1] * travelled)),
                                 static_cast<int>(std::floor(eye[2] + look[2] * travelled)))) {
            block = true;
            return;
        }
    }
}

void stop_breaking() {
    breaking = false;
    if (block_attack_held) {
        block_attack_held = false;
        platform::input::send(platform::input::Action::attack, false);
    }
}

void tick() {
    AutoClicker* clicker = module();
    auto* right = client::feature::Manager::instance().find<client::feature::impl::combat::RightClicker>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    const bool in_game = player != 0 && !rendering::is_menu_visible() && rendering::is_game_cursor_locked();
    game_ready = in_game;
    if (right != nullptr && right->is_enabled() && in_game) {
        right_item_ok = !right->use_item_whitelist() || sdk::actor::held_matches(sdk::Actor::from_address(player), right->item_whitelist());
    }
    if (clicker != nullptr && clicker->is_enabled() && in_game) {
        left_item_ok = !clicker->limit_items() || sdk::actor::held_matches(sdk::Actor::from_address(player), clicker->item_whitelist());
    }
    if (right != nullptr && right->is_enabled() && right->jitter() && in_game) {
        const auto now = Clock::now();
        static Clock::time_point right_jitter_tick{};
        if (now - right_jitter_tick >= kGameTick) {
            right_jitter_tick = now;
            std::lock_guard lock(engine_mutex);
            right_engine.update_jitter();
        }
    }
    const bool ready = clicker != nullptr && clicker->is_enabled() && in_game;
    if (!ready) {
        stop_breaking();
        blocked = true;
        return;
    }
    static bool entity = false;
    static bool block = false;
    static Clock::time_point scanned_at{};
    if ((clicker->trigger_mode() || clicker->break_blocks()) && Clock::now() - scanned_at >= kGameTick) {
        scanned_at = Clock::now();
        scan_crosshair(sdk::Actor::from_address(player), entity, block);
    } else if (!clicker->trigger_mode() && !clicker->break_blocks()) {
        entity = false;
        block = false;
    }
    hovering_entity = entity;

    bool should_break = false;
    if (!platform::input::held(platform::input::Action::attack)) {
        break_timer = Clock::now();
    } else if (clicker->break_blocks() &&
               Clock::now() - break_timer >= std::chrono::duration<double, std::milli>(clicker->break_blocks_delay())) {
        if (block &&
            (!clicker->break_blocks_whitelist() || sdk::actor::held_matches(sdk::Actor::from_address(player), clicker->break_blocks_items()))) {
            should_break = true;
        } else {
            break_timer = Clock::now();
        }
    }
    if (should_break) {
        breaking = true;
    } else {
        stop_breaking();
    }
    blocked = should_break;
    if (breaking && platform::input::held(platform::input::Action::attack) && !block_attack_held) {
        platform::input::send(platform::input::Action::attack, true);
        block_attack_held = true;
    }

    const auto now = Clock::now();
    if (now - jitter_tick >= kGameTick) {
        jitter_tick = now;
        if (clicker->jitter()) {
            std::lock_guard lock(engine_mutex);
            engine.update_jitter();
        }
    }
}

void apply_jitter(sdk::LocalPlayer, float* delta_in) {
    auto* delta = delta_in;
    if (delta == nullptr || !game_ready) {
        return;
    }
    int yaw = 0;
    int pitch = 0;
    {
        std::lock_guard lock(engine_mutex);
        const auto left = engine.take_jitter();
        const auto right = right_engine.take_jitter();
        yaw = left.yaw + right.yaw;
        pitch = left.pitch + right.pitch;
    }
    if (yaw == 0 && pitch == 0) {
        return;
    }
    const float base = kDefaultSensitivity * 0.6F + 0.2F;
    const float unit = base * base * base * 8.0F * kMouseDegrees;
    delta[1] += static_cast<float>(yaw) * unit;
    delta[0] += static_cast<float>(pitch) * unit;
}

void install() {
    if (running.exchange(true)) {
        return;
    }
    local_player::listen_turn(apply_jitter);
    worker = std::thread(run_worker);
    right_worker = std::thread(run_right_worker);
}

void remove() {
    if (!running.exchange(false)) {
        return;
    }
    if (worker.joinable()) {
        worker.join();
    }
    if (right_worker.joinable()) {
        right_worker.join();
    }
    stop_breaking();
}

}

const Registration registration{install, tick, remove};

}
