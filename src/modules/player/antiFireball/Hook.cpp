#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/reach/Reach.hpp"
#include "modules/player/antiFireball/AntiFireball.hpp"
#include "engine/abi/String.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "platform/Input.hpp"
#include "engine/sdk/actor/View.hpp"
#include "rendering/Overlay.hpp"
#include "engine/sdk/Layout.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <unordered_map>
#include <utility>

namespace bigtittes::engine::hook::impl::anti_fireball {
namespace {

using client::feature::impl::player::AntiFireball;
using Clock = std::chrono::steady_clock;
using Vec = std::array<float, 3>;
using logic::wrap_degrees;

using namespace sdk::entity::component;

constexpr std::size_t kMaxEntities = 512;
constexpr float kDegrees = logic::kDegreesPerRadian;
constexpr float kEyeHeight = sdk::actor::kEyeHeight;
constexpr float kVanillaReach = 3.0F;
// java's fireballs never slow down by themselves; the prediction keeps their 0.95 drag and zero push, bedrock
// fireballs carry no acceleration of their own
constexpr float kDrag = 0.95F;
constexpr float kCollisionBorder = 1.0F;
constexpr int kPredictTicks = 10;
constexpr auto kTick = std::chrono::milliseconds(50);

struct Box {
    Vec low{};
    Vec high{};

    [[nodiscard]] Box grow(float x, float y, float z) const {
        return {{low[0] - x, low[1] - y, low[2] - z}, {high[0] + x, high[1] + y, high[2] + z}};
    }
    [[nodiscard]] Box grow(float amount) const {
        return grow(amount, amount, amount);
    }
    [[nodiscard]] Box offset(const Vec& by) const {
        return {{low[0] + by[0], low[1] + by[1], low[2] + by[2]}, {high[0] + by[0], high[1] + by[1], high[2] + by[2]}};
    }
    // the box swept along a motion, like addCoord
    [[nodiscard]] Box sweep(const Vec& by) const {
        Box out = *this;
        for (int axis = 0; axis < 3; ++axis) {
            (by[axis] < 0.0F ? out.low[axis] : out.high[axis]) += by[axis];
        }
        return out;
    }
    [[nodiscard]] bool intersects(const Box& other) const {
        for (int axis = 0; axis < 3; ++axis) {
            if (other.high[axis] <= low[axis] || other.low[axis] >= high[axis]) {
                return false;
            }
        }
        return true;
    }
};

struct Ball {
    std::uint32_t identifier = 0;
    Vec position{};
    Vec previous{};
    Vec motion{};
    float width = 0.0F;
    float height = 0.0F;
    Box box{};
};

struct Self {
    std::uintptr_t player = 0;
    std::uint32_t identifier = 0;
    Vec feet{};
    Vec eye{};
    float yaw = 0.0F;
    float pitch = 0.0F;
};

struct State {
    Clock::time_point ticked_at{};
    // fireballs seen so far and the tick they showed up on; owners of the ones worth reflecting
    std::unordered_map<std::uint32_t, bool> is_fireball;
    std::unordered_map<std::uint32_t, int> first_seen;
    std::unordered_map<std::uint32_t, std::optional<std::uint32_t>> owners;
    int tick = 0;
    std::uint32_t target = 0;
    int swing_ticks = 0;
    bool attack_triggered = false;
    bool aiming = false;
    float aim_yaw = 0.0F;
    float aim_pitch = 0.0F;
    float speed = 0.0F;
    // silent aim turns a rotation of its own that only the server sees
    bool silent = false;
    float silent_yaw = 0.0F;
    float silent_pitch = 0.0F;
    bool stopping = false;
    bool hold_until_release = false;
    bool repress = false;
    Clock::time_point turned_at{};
};

State state;

AntiFireball* module() {
    return client::feature::Manager::instance().enabled<AntiFireball>();
}

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

float distance(const Vec& a, const Vec& b) {
    const float x = a[0] - b[0];
    const float y = a[1] - b[1];
    const float z = a[2] - b[2];
    return std::sqrt(x * x + y * y + z * z);
}

Vec add(const Vec& a, const Vec& b) {
    return {a[0] + b[0], a[1] + b[1], a[2] + b[2]};
}

Vec closest_point(const Box& box, const Vec& to) {
    return {std::clamp(to[0], box.low[0], box.high[0]), std::clamp(to[1], box.low[1], box.high[1]),
            std::clamp(to[2], box.low[2], box.high[2])};
}

// segment start + t * (end - start) against a box, the entry point when the segment crosses it
std::optional<Vec> intercept(const Box& box, const Vec& start, const Vec& end) {
    float enter = 0.0F;
    float leave = 1.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const float direction = end[axis] - start[axis];
        if (std::abs(direction) < 1.0e-7F) {
            if (start[axis] < box.low[axis] || start[axis] > box.high[axis]) {
                return std::nullopt;
            }
            continue;
        }
        float near_hit = (box.low[axis] - start[axis]) / direction;
        float far_hit = (box.high[axis] - start[axis]) / direction;
        if (near_hit > far_hit) {
            std::swap(near_hit, far_hit);
        }
        enter = std::max(enter, near_hit);
        leave = std::min(leave, far_hit);
        if (enter > leave) {
            return std::nullopt;
        }
    }
    return Vec{start[0] + (end[0] - start[0]) * enter, start[1] + (end[1] - start[1]) * enter,
               start[2] + (end[2] - start[2]) * enter};
}

bool solid_at(std::uintptr_t player, const Vec& point) {
    const std::uintptr_t block =
        sdk::world::block_at(sdk::LocalPlayer::from_address(player), static_cast<int>(std::floor(point[0])), static_cast<int>(std::floor(point[1])),
                             static_cast<int>(std::floor(point[2])));
    return block != 0 && sdk::world::is_solid(sdk::world::block_name(block));
}

// the first solid block along the segment, walked in small steps (fireballs move a block or two a tick)
std::optional<Vec> block_hit(std::uintptr_t player, const Vec& start, const Vec& end) {
    const float length = distance(start, end);
    const int steps = std::max(1, static_cast<int>(std::ceil(length / 0.1F)));
    for (int step = 1; step <= steps; ++step) {
        const float t = static_cast<float>(step) / static_cast<float>(steps);
        const Vec point{start[0] + (end[0] - start[0]) * t, start[1] + (end[1] - start[1]) * t,
                        start[2] + (end[2] - start[2]) * t};
        if (solid_at(player, point)) {
            return point;
        }
    }
    return std::nullopt;
}

float yaw_to(const Vec& from, const Vec& to) {
    return std::atan2(-(to[0] - from[0]), to[2] - from[2]) * kDegrees;
}

float pitch_to(const Vec& eye, const Vec& to) {
    const float x = to[0] - eye[0];
    const float z = to[2] - eye[2];
    return -std::atan2(to[1] - eye[1], std::sqrt(x * x + z * z)) * kDegrees;
}

// yaw from the feet, pitch from the eyes
std::array<float, 2> rotation_to(const Self& self, const Vec& target) {
    return {yaw_to(self.feet, target), pitch_to(self.eye, target)};
}

bool read_self(sdk::Actor player, Self& out) {
    float box[6]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kShape, kShapeSize), box, 6) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return false;
    }
    out.player = player.address();
    read(player.address() + kContextIdentifier, out.identifier);
    out.feet = {(box[0] + box[3]) * 0.5F, box[1], (box[2] + box[5]) * 0.5F};
    out.eye = {out.feet[0], out.feet[1] + kEyeHeight, out.feet[2]};
    out.pitch = rotation[0];
    out.yaw = rotation[1];
    return true;
}

bool fireball_type(sdk::Actor player, std::uint32_t identifier) {
    if (const auto found = state.is_fireball.find(identifier); found != state.is_fireball.end()) {
        return found->second;
    }
    const std::uintptr_t actor = sdk::actor::actor_of(player, identifier).address();
    std::string type = actor != 0 ? abi::read_string(actor + layout::NameTag::ActorIdentifier, 160) : std::string();
    if (const auto bracket = type.find('<'); bracket != std::string::npos) {
        type.resize(bracket);
    }
    // every EntityFireball: large and small fireballs, the dragon's and the wither's skulls
    const bool fireball = type.find("fireball") != std::string::npos || type.find("wither_skull") != std::string::npos;
    if (actor != 0 && !type.empty()) {
        state.is_fireball[identifier] = fireball;
    }
    return fireball;
}

bool read_ball(std::uintptr_t player, std::uint32_t identifier, Ball& out) {
    const auto player_ref = sdk::Actor::from_address(player);
    float vector[9]{};
    float box[6]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_ref, identifier, kStateVector, kStateVectorSize),
                                  vector, 9) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_ref, identifier, kShape, kShapeSize), box, 6)) {
        return false;
    }
    out.identifier = identifier;
    out.position = {vector[0], vector[1], vector[2]};
    out.previous = {vector[3], vector[4], vector[5]};
    // the client keeps no motion for other actors (the delta reads 0 after the spawn tick), so their motion is
    // how far they moved since last tick
    out.motion = {vector[0] - vector[3], vector[1] - vector[4], vector[2] - vector[5]};
    out.box = {{box[0], box[1], box[2]}, {box[3], box[4], box[5]}};
    out.width = (box[3] - box[0]) * 0.5F;
    out.height = box[4] - box[1];
    return true;
}

// a player owner on our team or friends list doesn't count; no owner at all still does
bool valid_owner(std::uintptr_t player, const targeting::Target* owner) {
    return owner == nullptr ||
        (!targeting::is_teammate(player, *owner) && !targeting::is_friend(player, owner->identifier));
}

// the closest player to a fireball the moment it appears is taken as whoever threw it
void note_new(std::uintptr_t player, const Ball& ball,
              const std::array<targeting::Target, targeting::max_targets>& targets, std::size_t count) {
    const Box search = ball.box.grow(2.0F);
    const targeting::Target* owner = nullptr;
    float closest = std::numeric_limits<float>::max();
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (!target.player ||
            !search.intersects(
                {{target.low[0], target.low[1], target.low[2]}, {target.high[0], target.high[1], target.high[2]}})) {
            continue;
        }
        const float gap = distance({target.position[0], target.position[1], target.position[2]}, ball.position);
        if (gap < closest) {
            closest = gap;
            owner = &target;
        }
    }
    if (valid_owner(player, owner)) {
        state.owners[ball.identifier] =
            owner != nullptr ? std::optional<std::uint32_t>(owner->identifier) : std::nullopt;
    }
}

// steps the fireball 10 ticks ahead; 0 when it would hit us, else how close it gets (999 when never within 4)
float predict_distance(const Self& self, const Ball& ball,
                       const std::array<targeting::Target, targeting::max_targets>& targets, std::size_t count) {
    float closest = 999.0F;
    Vec position = ball.position;
    Vec velocity = ball.motion;
    for (int tick = 0; tick < kPredictTicks; ++tick) {
        const Vec start = position;
        Vec end = add(position, velocity);
        std::optional<Vec> hit = block_hit(self.player, start, end);
        if (hit) {
            end = *hit;
        }
        Box box{{position[0] - ball.width, position[1], position[2] - ball.width},
                {position[0] + ball.width, position[1] + ball.height, position[2] + ball.width}};
        const Box reach = box.sweep(velocity).grow(1.0F);
        std::uint32_t hit_entity = 0;
        float nearest = 0.0F;
        for (std::size_t index = 0; index < count; ++index) {
            const targeting::Target& target = targets[index];
            const Box candidate =
                Box{{target.low[0], target.low[1], target.low[2]}, {target.high[0], target.high[1], target.high[2]}};
            if (!candidate.intersects(reach)) {
                continue;
            }
            const std::optional<Vec> crossing = intercept(candidate.grow(0.3F), start, end);
            if (!crossing) {
                continue;
            }
            const float gap = distance(start, *crossing);
            if (gap >= nearest && nearest != 0.0F) {
                continue;
            }
            nearest = gap;
            hit_entity = target.identifier;
            hit = crossing;
        }
        if (hit) {
            if (hit_entity != 0 && hit_entity == self.identifier) {
                return 0.0F;
            }
            return distance(self.feet, *hit);
        }
        position = add(position, velocity);
        box = box.offset(velocity);
        const float gap = distance(self.feet, closest_point(box.grow(1.0F), self.eye));
        if (gap <= 4.0F && gap < closest) {
            closest = gap;
        }
        for (float& axis : velocity) {
            axis *= kDrag;
        }
    }
    return closest;
}

int age(std::uint32_t identifier) {
    const auto found = state.first_seen.find(identifier);
    return found == state.first_seen.end() ? 0 : state.tick - found->second;
}

bool incoming(const Self& self, const Ball& ball) {
    const Vec last_motion{ball.position[0] - ball.previous[0], ball.position[1] - ball.previous[1],
                          ball.position[2] - ball.previous[2]};
    const Vec predicted{ball.position[0] + ball.motion[0] * kDrag, ball.position[1] + ball.motion[1] * kDrag,
                        ball.position[2] + ball.motion[2] * kDrag};
    const float current = distance(self.feet, ball.position);
    const bool closer =
        distance(self.feet, predicted) < current && distance(self.feet, add(ball.position, last_motion)) < current;
    if (!closer) {
        return false;
    }
    // a fresh fireball right on top of us and behind us is one we just threw
    const float relative = wrap_degrees(yaw_to(self.feet, ball.position) - self.yaw);
    return !(age(ball.identifier) <= 4 && current <= 2.5F && std::abs(relative) > 90.0F);
}

float reach_distance() {
    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    return reach != nullptr && reach->is_enabled() ? static_cast<float>(reach->maximum_range()) : kVanillaReach;
}

bool looking_at(const Self& self, float yaw, float pitch, const Box& box) {
    const float yaw_radians = yaw / kDegrees;
    const float pitch_radians = pitch / kDegrees;
    const float limit = reach_distance();
    const Vec look{-std::sin(yaw_radians) * std::cos(pitch_radians) * limit, -std::sin(pitch_radians) * limit,
                   std::cos(yaw_radians) * std::cos(pitch_radians) * limit};
    const Vec end = add(self.eye, look);
    const std::optional<Vec> crossing = intercept(box, self.eye, end);
    return crossing && !block_hit(self.player, self.eye, *crossing);
}

bool can_acquire() {
    return rendering::is_game_cursor_locked() && !rendering::is_menu_visible();
}

void attack_directly(std::uintptr_t player, std::uint32_t identifier, const Vec& at) {
    const auto player_ref = sdk::Actor::from_address(player);
    sdk::actor::swing(player_ref);
    sdk::actor::attack(player_ref, sdk::actor::actor_of(player_ref, identifier), at.data());
}

void stop_moving(const AntiFireball& anti) {
    if (anti.stop_movement()) {
        state.stopping = true;
    }
}

void restore_movement(const AntiFireball& anti) {
    if (!state.stopping) {
        return;
    }
    state.stopping = false;
    // without move on finish the keys stay up until they're pressed again; with it, keys still held go back down
    state.hold_until_release = !anti.move_on_finish();
    state.repress = anti.move_on_finish();
}

void clear_target(const AntiFireball& anti) {
    state.target = 0;
    state.swing_ticks = 0;
    state.attack_triggered = false;
    state.aiming = false;
    restore_movement(anti);
}

void select_target(const AntiFireball& anti, const Self& self,
                   const std::array<targeting::Target, targeting::max_targets>& targets, std::size_t count) {
    if (state.target != 0 && state.swing_ticks <= 0) {
        return;
    }
    std::uint32_t closest_ball = 0;
    float closest = std::numeric_limits<float>::max();
    for (const auto& [identifier, owner] : state.owners) {
        Ball ball;
        if (!read_ball(self.player, identifier, ball)) {
            continue;
        }
        const float predicted = predict_distance(self, ball, targets, count);
        if (!incoming(self, ball) || predicted > 6.0F || predicted >= closest) {
            continue;
        }
        const auto rotation = rotation_to(self, ball.position);
        const float yaw_difference = std::abs(wrap_degrees(rotation[0] - self.yaw));
        const float pitch_difference = self.pitch - rotation[1];
        if (yaw_difference > anti.angle_limit() || pitch_difference > anti.angle_limit() / 2.0) {
            continue;
        }
        closest = predicted;
        closest_ball = identifier;
    }
    if (closest_ball != 0 && closest_ball != state.target) {
        state.swing_ticks = 0;
        state.attack_triggered = false;
        state.target = closest_ball;
        if (!state.aiming) {
            state.silent = anti.silent_aim();
            state.silent_yaw = self.yaw;
            state.silent_pitch = self.pitch;
        }
    }
}

void refresh(std::uintptr_t player, const std::array<targeting::Target, targeting::max_targets>& targets,
             std::size_t count) {
    const auto player_ref = sdk::Actor::from_address(player);
    std::array<sdk::entity::Found, kMaxEntities> found{};
    const std::size_t entities = sdk::entity::each_with(player_ref, kStateVector, kStateVector, kStateVectorSize, found);
    std::unordered_map<std::uint32_t, bool> present;
    for (std::size_t index = 0; index < entities; ++index) {
        const std::uint32_t identifier = found[index].identifier;
        if (!fireball_type(player_ref, identifier)) {
            continue;
        }
        present[identifier] = true;
        if (state.first_seen.emplace(identifier, state.tick).second) {
            Ball ball;
            if (read_ball(player, identifier, ball)) {
                note_new(player, ball, targets, count);
            }
        }
    }
    std::erase_if(state.owners, [&](const auto& entry) {
        return !present.contains(entry.first);
    });
    std::erase_if(state.first_seen, [&](const auto& entry) {
        return !present.contains(entry.first);
    });
    if (state.is_fireball.size() > 4096) {
        state.is_fireball.clear();
    }
}

void game_tick(AntiFireball& anti, const Self& self) {
    ++state.tick;
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(self.player, targets);
    refresh(self.player, targets, count);
    if (can_acquire()) {
        select_target(anti, self, targets, count);
    }
    if (state.target == 0) {
        state.aiming = false;
        return;
    }
    Ball ball;
    const bool alive = read_ball(self.player, state.target, ball);
    const bool threat = alive &&
        (state.attack_triggered || (incoming(self, ball) && predict_distance(self, ball, targets, count) <= 6.0F));
    if (!alive || !can_acquire() || !threat) {
        clear_target(anti);
        return;
    }
    const Box expanded =
        Box{{ball.position[0] - ball.width, ball.position[1], ball.position[2] - ball.width},
            {ball.position[0] + ball.width, ball.position[1] + ball.height, ball.position[2] + ball.width}}
            .grow(kCollisionBorder);
    // once it's on top of us the closest point is our own eye and the angle is garbage, keep the last one
    const Vec aim_point = closest_point(expanded.grow(-1.0F), self.eye);
    if (distance(aim_point, self.eye) > 0.05F) {
        const auto aim = rotation_to(self, aim_point);
        state.aim_yaw = aim[0];
        state.aim_pitch = aim[1];
    }
    state.speed = static_cast<float>(anti.aim_speed()) * 1.5F;
    state.aiming = true;
    stop_moving(anti);

    // where it'll be when the swing lands
    const Box predicted = ball.box.offset(ball.motion);
    const float yaw = state.silent ? state.silent_yaw : self.yaw;
    const float pitch = state.silent ? state.silent_pitch : self.pitch;
    if (!state.attack_triggered && looking_at(self, yaw, pitch, predicted.grow(0.1F))) {
        // a synthetic click hits whatever the game's own pick landed on, which lags a fast fireball by a frame and
        // missed it close up; the attack call hits the fireball we lined up with
        attack_directly(self.player, state.target, ball.position);
        state.attack_triggered = true;
        state.swing_ticks = 0;
    }
    if (state.attack_triggered) {
        state.speed = 2.0F;
        if (state.swing_ticks++ > 5) {
            clear_target(anti);
        }
    }
}

// turns at most speed degrees a tick, easing out over the last stretch
float step_towards(float difference, float speed, float elapsed) {
    const float limit = speed * elapsed / 0.05F;
    const float eased = limit * std::clamp(std::abs(difference) / std::max(speed * 2.0F, 1.0F), 0.25F, 1.0F);
    return std::clamp(difference, -eased, eased);
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player = local_player_ref.address();
    AntiFireball* anti = module();
    if (anti == nullptr || player == 0) {
        if (state.target != 0 || state.stopping) {
            state = State{};
        }
        return;
    }
    Self self;
    if (!read_self(sdk::as_actor(local_player_ref), self)) {
        return;
    }
    const auto now = Clock::now();
    const float elapsed = state.turned_at == Clock::time_point{}
        ? 0.0F
        : std::min(std::chrono::duration<float>(now - state.turned_at).count(), 0.1F);
    state.turned_at = now;
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        game_tick(*anti, self);
    }
    if (!state.aiming) {
        return;
    }
    if (state.silent) {
        state.silent_yaw += step_towards(wrap_degrees(state.aim_yaw - state.silent_yaw), state.speed, elapsed);
        state.silent_pitch += step_towards(state.aim_pitch - state.silent_pitch, state.speed, elapsed);
        return;
    }
    const float yaw_difference = wrap_degrees(state.aim_yaw - self.yaw);
    const float pitch_difference = state.aim_pitch - self.pitch;
    // within half a degree counts as there
    if (delta != nullptr && (std::abs(yaw_difference) > 0.5F || std::abs(pitch_difference) > 0.5F)) {
        delta[1] += step_towards(yaw_difference, state.speed, elapsed);
        delta[0] -= step_towards(pitch_difference, state.speed, elapsed);
    }
}

bool any_walk_key() {
    using platform::input::Action;
    return platform::input::held(Action::forward) || platform::input::held(Action::back) ||
        platform::input::held(Action::left) || platform::input::held(Action::right);
}

// the game only sets a key's move bit when the key goes down, so one we cleared stays off while it's still held
void repress_walk_keys(sdk::Actor player) {
    using platform::input::Action;
    const std::uintptr_t input = sdk::actor::move_input_state(player);
    if (input == 0) {
        return;
    }
    constexpr std::pair<Action, std::uint32_t> keys[]{{Action::forward, sdk::actor::move_forward},
                                                      {Action::back, sdk::actor::move_back},
                                                      {Action::left, sdk::actor::move_left},
                                                      {Action::right, sdk::actor::move_right}};
    for (const auto& [action, bit] : keys) {
        if (platform::input::held(action)) {
            sdk::actor::set_move_input(input, bit, true);
        }
    }
}

void on_write(std::uintptr_t packet) {
    if (!local_player::on_game_thread()) {
        return;
    }
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (player == 0 || module() == nullptr) {
        state.hold_until_release = false;
        return;
    }
    if (state.hold_until_release && !any_walk_key()) {
        state.hold_until_release = false;
    }
    if (state.stopping || state.hold_until_release) {
        sdk::actor::clear_walk_input(sdk::Actor::from_address(player));
    } else if (state.repress) {
        state.repress = false;
        repress_walk_keys(sdk::Actor::from_address(player));
    }
    if (state.aiming && state.silent) {
        const float rotation[2]{state.silent_pitch, state.silent_yaw};
        sdk::entity::write_bytes(packet + auth_input::rotation, rotation, sizeof(rotation));
        sdk::entity::write_bytes(packet + auth_input::head_yaw, &state.silent_yaw, sizeof(state.silent_yaw));
    }
}

void install() {
    local_player::listen_turn(&on_turn);
    auth_input::listen_write(&on_write);
}

void remove() {
    state = State{};
}

}

const Registration registration{install, nullptr, remove};

}
