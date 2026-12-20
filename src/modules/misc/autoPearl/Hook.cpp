#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/autoPearl/AutoPearl.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/rotation/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

namespace bigtittes::engine::hook::impl::auto_pearl {
namespace {

using client::feature::impl::misc::AutoPearl;
using Clock = std::chrono::steady_clock;

constexpr float kMaxPlayerDistance = 10.0F;
using sdk::actor::kHotbarSlots;
constexpr double kProjectileSpeed = 1.5;
constexpr double kProjectileGravity = 0.03;
constexpr double kLowestY = -128.0;
// the landing ray walks each tick's segment this finely
constexpr double kRayStep = 0.1;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kStateTimeout = std::chrono::milliseconds(5000);
constexpr auto kThrowDelay = std::chrono::milliseconds(100);
constexpr auto kOwnPearlWindow = std::chrono::milliseconds(1000);

enum class Phase { acquiring_pearl, acquiring_aimlock, pending_aimjob, pending_throw, pending_reset };

struct Pearl {
    std::uint32_t identifier = 0;
    double position[3]{};
    double motion[3]{};
    bool on_ground = false;
};

struct Tracked {
    std::uint32_t owner = 0;
    bool owner_is_self = false;
};

struct AimLock {
    std::uint32_t pearl = 0;
    std::uint32_t owner = 0;
    double landing[3]{};
    rotation::Turn turn;
};

struct State {
    bool running = false;
    Phase phase = Phase::acquiring_pearl;
    std::unordered_map<std::uint32_t, Tracked> tracked;
    std::unordered_set<std::uint32_t> handled;
    std::unordered_set<std::uint32_t> seen;
    std::optional<std::uint32_t> pending;
    std::optional<AimLock> aim_lock;
    int saved_slot = -1;
    bool use_down = false;
    bool use_was_held = false;
    Clock::time_point state_since{};
    Clock::time_point throw_at{};
    Clock::time_point cooldown_from{};
    Clock::time_point pearl_used_at{};
    Clock::time_point ticked_at{};
};

std::mutex state_mutex;
State state;

AutoPearl* module() {
    return client::feature::Manager::instance().enabled<AutoPearl>();
}

double distance(const double* a, const double* b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

std::vector<Pearl> pearls(std::uintptr_t player) {
    std::vector<Pearl> out;
    for (const targeting::Entity& entity : targeting::entities_of_type(player, "ender_pearl")) {
        Pearl pearl;
        pearl.identifier = entity.identifier;
        for (int axis = 0; axis < 3; ++axis) {
            pearl.position[axis] = entity.position[axis];
            pearl.motion[axis] = entity.motion[axis];
        }
        pearl.on_ground = entity.on_ground;
        out.push_back(pearl);
    }
    return out;
}

const Pearl* find_pearl(const std::vector<Pearl>& all, std::uint32_t identifier) {
    for (const Pearl& pearl : all) {
        if (pearl.identifier == identifier) {
            return &pearl;
        }
    }
    return nullptr;
}

// the thrower: the closest player (us included) within 10 blocks of the pearl when it was first seen
std::optional<Tracked> track(std::uintptr_t player, const Pearl& pearl) {
    if (const auto found = state.tracked.find(pearl.identifier); found != state.tracked.end()) {
        return found->second;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const std::uint32_t self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    std::optional<Tracked> nearest;
    double nearest_distance = kMaxPlayerDistance;
    for (std::size_t index = 0; index < count; ++index) {
        if (!targets[index].player) {
            continue;
        }
        const double position[3]{targets[index].position[0], targets[index].position[1], targets[index].position[2]};
        if (const double gap = distance(position, pearl.position); gap <= nearest_distance) {
            nearest_distance = gap;
            nearest = Tracked{targets[index].identifier, targets[index].identifier == self};
        }
    }
    if (nearest) {
        state.tracked.emplace(pearl.identifier, *nearest);
    }
    return nearest;
}

std::string block_name(std::uintptr_t player, double x, double y, double z) {
    std::string name = sdk::world::block_name(sdk::world::block_at(
        sdk::LocalPlayer::from_address(player), static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), static_cast<int>(std::floor(z))));
    for (const std::string_view prefix : {"tile.", "minecraft:"}) {
        if (name.starts_with(prefix)) {
            name.erase(0, prefix.size());
        }
    }
    return name;
}

// the pearl flown tick by tick (drag 0.99, 0.8 in water, gravity 0.03) until its path meets a block; water doesn't stop
// it
std::optional<std::array<double, 3>> predict_landing(std::uintptr_t player, const Pearl& pearl) {
    double position[3]{pearl.position[0], pearl.position[1], pearl.position[2]};
    double motion[3]{pearl.motion[0], pearl.motion[1], pearl.motion[2]};
    const bool in_water = block_name(player, position[0], position[1], position[2]).find("water") != std::string::npos;
    while (true) {
        const double length = std::sqrt(motion[0] * motion[0] + motion[1] * motion[1] + motion[2] * motion[2]);
        const int samples = std::max(1, static_cast<int>(std::ceil(length / kRayStep)));
        for (int sample = 1; sample <= samples; ++sample) {
            const double fraction = static_cast<double>(sample) / samples;
            const double point[3]{position[0] + motion[0] * fraction, position[1] + motion[1] * fraction,
                                  position[2] + motion[2] * fraction};
            const std::string name = block_name(player, point[0], point[1], point[2]);
            if (!name.empty() && name != "air" && name.find("water") == std::string::npos &&
                sdk::world::is_solid(name)) {
                return std::array<double, 3>{point[0], point[1], point[2]};
            }
        }
        for (int axis = 0; axis < 3; ++axis) {
            position[axis] += motion[axis];
        }
        if (position[1] < kLowestY) {
            return std::nullopt;
        }
        const double drag = in_water ? 0.8 : 0.99;
        for (double& axis : motion) {
            axis *= drag;
        }
        motion[1] -= kProjectileGravity;
    }
}

struct Self {
    double feet[3]{};
    double eye[3]{};
    float yaw = 0.0F;
    float pitch = 0.0F;
};

Self self_of(const sdk::actor::View& view) {
    return Self{{view.x, view.y, view.z}, {view.x, view.y + 1.62, view.z}, view.yaw, view.pitch};
}

// the low throw that reaches the point at 1.5 blocks a tick and 0.03 gravity, pushed 5 degrees further out
std::optional<float> compute_throw_pitch(const Self& self, const double* target) {
    const float yaw = self.yaw / kRadians;
    const double source[3]{self.feet[0] - std::cos(yaw) * 0.16, self.eye[1] - 0.1, self.feet[2] - std::sin(yaw) * 0.16};
    const double speed_squared = kProjectileSpeed * kProjectileSpeed;
    const double horizontal = std::hypot(target[0] - source[0], target[2] - source[2]);
    const double vertical = target[1] - source[1];
    const double discriminant = speed_squared * speed_squared -
        kProjectileGravity * (kProjectileGravity * horizontal * horizontal + 2.0 * vertical * speed_squared);
    if (discriminant < 0.0) {
        return std::nullopt;
    }
    const double low_angle = std::atan((speed_squared - std::sqrt(discriminant)) / (kProjectileGravity * horizontal));
    if (!std::isfinite(low_angle)) {
        return std::nullopt;
    }
    float pitch = static_cast<float>(-low_angle * kRadians);
    pitch = pitch < 0.0F ? pitch - 5.0F : (pitch > 0.0F ? pitch + 5.0F : pitch);
    return std::clamp(pitch, -90.0F, 90.0F);
}

float angle_to_point(const Self& self, double x, double z) {
    const float target = static_cast<float>(std::atan2(-(x - self.feet[0]), z - self.feet[2]) * kRadians);
    return static_cast<float>(logic::wrap_degrees(target - self.yaw));
}

bool pearl_in_range(const AutoPearl& auto_pearl, const Self& self, const double* point) {
    if (std::abs(angle_to_point(self, point[0], point[2])) > auto_pearl.angle_limit() / 2.0) {
        return false;
    }
    if (distance(self.feet, point) <= auto_pearl.distance_limit()) {
        return false;
    }
    return !auto_pearl.vertical_check() || point[1] - self.feet[1] < 7.0;
}

bool landing_valid(const AutoPearl& auto_pearl, const Self& self, const double* point) {
    return pearl_in_range(auto_pearl, self, point) && compute_throw_pitch(self, point).has_value();
}

int find_pearl_slot(sdk::Actor player) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(player, slot, item) && item.name == "ender_pearl") {
            return slot;
        }
    }
    return -1;
}

bool holding_allowed_item(const AutoPearl& auto_pearl, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!auto_pearl.limit_to_items()) {
        return true;
    }
    sdk::actor::HeldItem held;
    if (sdk::actor::held_item(player_ref, held) && held.name == "ender_pearl") {
        return true;
    }
    return sdk::actor::held_matches(player_ref, auto_pearl.allowed_items());
}

bool enough_health(const AutoPearl& auto_pearl, std::uintptr_t player) {
    const auto health = sdk::actor::attribute(sdk::Actor::from_address(player), sdk::actor::Attribute::health);
    return health && health->current > 0.0F && health->current >= auto_pearl.min_health();
}

bool on_cooldown(const AutoPearl& auto_pearl) {
    const auto seconds = static_cast<long long>(auto_pearl.cooldown());
    if (seconds <= 0) {
        return false;
    }
    return std::chrono::duration_cast<std::chrono::seconds>(Clock::now() - state.cooldown_from).count() < seconds;
}

double owner_distance(std::uintptr_t player, const Self& self, std::uint32_t owner) {
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    for (std::size_t index = 0; index < count; ++index) {
        if (targets[index].identifier == owner) {
            const double position[3]{targets[index].position[0], targets[index].position[1] - 1.62,
                                     targets[index].position[2]};
            return distance(self.feet, position);
        }
    }
    return -1.0;
}

bool should_throw_at(const AutoPearl& auto_pearl, std::uintptr_t player, const sdk::actor::View& view, const Self& self,
                     const Pearl& pearl, const Tracked& tracked, std::array<double, 3>& landing) {
    if (find_pearl_slot(sdk::Actor::from_address(player)) == -1 || !holding_allowed_item(auto_pearl, player) ||
        !enough_health(auto_pearl, player) || on_cooldown(auto_pearl) ||
        (state.aim_lock && !rotation::done(state.aim_lock->turn, view)) || pearl.on_ground || tracked.owner_is_self) {
        return false;
    }
    const auto predicted = predict_landing(player, pearl);
    if (!predicted) {
        return false;
    }
    landing = *predicted;
    const double owner = owner_distance(player, self, tracked.owner);
    if (owner < 0.0 || distance(self.feet, landing.data()) <= owner) {
        return false;
    }
    return landing_valid(auto_pearl, self, landing.data()) && !state.handled.contains(pearl.identifier);
}

void begin_aim_lock(const AutoPearl& auto_pearl, const sdk::actor::View& view, const Self& self, const Pearl& pearl,
                    const Tracked& tracked, const std::array<double, 3>& landing) {
    const auto pitch = compute_throw_pitch(self, landing.data());
    if (!pitch) {
        return;
    }
    AimLock lock;
    lock.pearl = pearl.identifier;
    lock.owner = tracked.owner;
    std::copy(landing.begin(), landing.end(), lock.landing);
    lock.turn = rotation::start(view, auto_pearl.silent_aim());
    // aimed at the landing point from the eye on every update, with the throw's pitch held
    lock.turn.has_point = true;
    std::copy(landing.begin(), landing.end(), lock.turn.point);
    lock.turn.has_fixed_pitch = true;
    lock.turn.fixed_pitch = *pitch;
    lock.turn.target_yaw =
        static_cast<float>(std::atan2(-(landing[0] - self.eye[0]), landing[2] - self.eye[2]) * kRadians);
    lock.turn.target_pitch = *pitch;
    lock.turn.speed = auto_pearl.aim_speed() * 0.2F;
    lock.turn.tolerance = 0.5F;
    lock.turn.scale_axes = true;
    lock.turn.acceleration = rotation::Acceleration::linear;
    lock.turn.clamp_to_remaining = true;
    lock.turn.randomize = true;
    state.aim_lock = lock;
    state.state_since = Clock::now();
    state.phase = Phase::acquiring_aimlock;
}

void release_use() {
    if (state.use_down) {
        platform::input::send(platform::input::Action::use, false);
        state.use_down = false;
    }
}

void reset_state() {
    state.aim_lock.reset();
    silent_rotation::release(&state);
    state.pending.reset();
    state.phase = Phase::acquiring_pearl;
    state.state_since = Clock::now();
}

bool state_still_valid(const AutoPearl& auto_pearl, std::uintptr_t player, const Self& self) {
    if (!holding_allowed_item(auto_pearl, player) || !enough_health(auto_pearl, player)) {
        return false;
    }
    return !state.aim_lock || landing_valid(auto_pearl, self, state.aim_lock->landing);
}

// new pearls this tick: ours start the cooldown when we just threw one, an enemy's is chased in Aggro
void watch_new_pearls(const AutoPearl& auto_pearl, std::uintptr_t player, const std::vector<Pearl>& all) {
    std::unordered_set<std::uint32_t> now;
    for (const Pearl& pearl : all) {
        now.insert(pearl.identifier);
        if (state.seen.contains(pearl.identifier)) {
            continue;
        }
        const auto tracked = track(player, pearl);
        if (!tracked) {
            continue;
        }
        if (tracked->owner_is_self) {
            if (auto_pearl.cooldown() > 0.0 && Clock::now() - state.pearl_used_at <= kOwnPearlWindow) {
                state.cooldown_from = Clock::now();
            }
        } else {
            state.pending = pearl.identifier;
        }
    }
    state.seen = std::move(now);
    std::erase_if(state.tracked, [&](const auto& entry) {
        return !state.seen.contains(entry.first);
    });
}

// false once an On bind run is over and the module should switch off
bool game_tick(const AutoPearl& auto_pearl, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    release_use();
    const Self self = self_of(view);
    const std::vector<Pearl> all = pearls(player);
    watch_new_pearls(auto_pearl, player, all);
    if (state.phase != Phase::acquiring_pearl && Clock::now() - state.state_since > kStateTimeout) {
        reset_state();
    }
    Phase previous = state.phase;
    do {
        previous = state.phase;
        if (state.phase != Phase::acquiring_pearl && state.phase != Phase::pending_reset &&
            !state_still_valid(auto_pearl, player, self)) {
            reset_state();
            break;
        }
        switch (state.phase) {
        case Phase::acquiring_pearl: {
            if (state.aim_lock) {
                state.phase = Phase::acquiring_aimlock;
                break;
            }
            if (auto_pearl.on_bind()) {
                // newest first, like the reference's reversed entity list
                for (auto pearl = all.rbegin(); pearl != all.rend(); ++pearl) {
                    const auto tracked = track(player, *pearl);
                    std::array<double, 3> landing{};
                    if (tracked && should_throw_at(auto_pearl, player, view, self, *pearl, *tracked, landing)) {
                        begin_aim_lock(auto_pearl, view, self, *pearl, *tracked, landing);
                        break;
                    }
                }
                if (state.phase != previous) {
                    continue;
                }
                return false;
            }
            if (!state.pending) {
                break;
            }
            if (const Pearl* pearl = find_pearl(all, *state.pending)) {
                const auto tracked = track(player, *pearl);
                std::array<double, 3> landing{};
                if (tracked && should_throw_at(auto_pearl, player, view, self, *pearl, *tracked, landing)) {
                    begin_aim_lock(auto_pearl, view, self, *pearl, *tracked, landing);
                }
            }
            state.pending.reset();
            break;
        }
        case Phase::acquiring_aimlock:
            if (auto_pearl.silent_aim() && silent_rotation::held_by_other(&state)) {
                break;
            }
            state.handled.insert(state.aim_lock->pearl);
            state.phase = Phase::pending_aimjob;
            break;
        case Phase::pending_aimjob:
            if (rotation::done(state.aim_lock->turn, view)) {
                // the pearl goes in hand now, the throw waits out the delay so the slot change lands first
                state.saved_slot = sdk::actor::selected_slot(player_ref);
                if (const int slot = find_pearl_slot(player_ref); slot != -1) {
                    sdk::actor::select_slot(player_ref, slot);
                }
                state.phase = Phase::pending_throw;
                state.throw_at = Clock::now() + kThrowDelay;
            }
            break;
        case Phase::pending_throw: {
            if (Clock::now() < state.throw_at) {
                break;
            }
            const int slot = find_pearl_slot(player_ref);
            if (slot == -1) {
                return false;
            }
            if (sdk::actor::selected_slot(player_ref) != slot) {
                sdk::actor::select_slot(player_ref, slot);
            }
            platform::input::send(platform::input::Action::use, true);
            state.use_down = true;
            state.cooldown_from = Clock::now();
            state.phase = Phase::pending_reset;
            return true;
        }
        case Phase::pending_reset:
            if (state.saved_slot != -1) {
                sdk::actor::select_slot(player_ref, state.saved_slot);
                state.saved_slot = -1;
            }
            reset_state();
            if (auto_pearl.on_bind()) {
                return false;
            }
            return true;
        }
    } while (previous != state.phase);
    return true;
}

void finish(std::uintptr_t player) {
    release_use();
    if (player != 0 && state.saved_slot != -1) {
        sdk::actor::select_slot(sdk::Actor::from_address(player), state.saved_slot);
    }
    state.aim_lock.reset();
    silent_rotation::release(&state);
    const auto cooldown_from = state.cooldown_from;
    const auto pearl_used_at = state.pearl_used_at;
    auto handled = std::move(state.handled);
    state = State{};
    state.cooldown_from = cooldown_from;
    state.pearl_used_at = pearl_used_at;
    state.handled = std::move(handled);
}

void note_pearl_use(sdk::Actor player) {
    const bool held = platform::input::held(platform::input::Action::use);
    if (held && !state.use_was_held) {
        sdk::actor::HeldItem item;
        if (sdk::actor::held_item(player, item) && item.name == "ender_pearl") {
            state.pearl_used_at = Clock::now();
        }
    }
    state.use_was_held = held;
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    AutoPearl* auto_pearl = module();
    std::lock_guard lock(state_mutex);
    if (auto_pearl == nullptr || player == 0) {
        if (state.running) {
            finish(player);
        }
        return;
    }
    sdk::actor::View view;
    if (!sdk::actor::read_view(player_actor, view)) {
        return;
    }
    note_pearl_use(player_actor);
    if (!state.running) {
        state.running = true;
        state.state_since = Clock::now();
        state.ticked_at = Clock::now() - kTick;
        // pearls already in the air when it turns on count as seen, Aggro only chases ones thrown after
        for (const Pearl& pearl : pearls(player)) {
            state.seen.insert(pearl.identifier);
        }
    }
    const auto now = Clock::now();
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        if (!game_tick(*auto_pearl, player, view)) {
            finish(player);
            auto_pearl->set_enabled(false);
            return;
        }
    }
    if (state.aim_lock && state.phase != Phase::acquiring_aimlock && state.phase != Phase::acquiring_pearl) {
        rotation::step(state.aim_lock->turn, view, delta, &state);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    finish(0);
}

}

const Registration registration{install, nullptr, remove};

}
