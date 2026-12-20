#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/player/backTrack/BackTrack.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/incoming/Hold.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Session.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <utility>

namespace bigtittes::engine::hook::impl::back_track {
namespace {

using client::feature::impl::player::BackTrack;
using Clock = std::chrono::steady_clock;
using Vec3 = std::array<float, 3>;

constexpr int kStartGame = 0x0B;
constexpr int kAddPlayer = 0x0C;
constexpr int kRemoveActor = 0x0E;
constexpr int kMoveActorAbsolute = 0x12;
constexpr int kMovePlayer = 0x13;
constexpr int kSetActorMotion = 0x28;
constexpr int kChangeDimension = 0x3D;
constexpr int kMoveActorDelta = 0x6F;
constexpr std::uintptr_t kPacketRuntimeId = 0x30;
constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");
constexpr std::uint32_t kUniqueId = sdk::entity::type_hash("ActorUniqueIDComponent");
using namespace sdk::entity::component;
constexpr float kRayGrow = 0.1F;
// the drawn box: the target's width plus its collision border, lifted off the ground a little
constexpr float kBorder = 0.1F;
constexpr float kLift = 0.01F;
constexpr int kInterpolationSteps = 3;
constexpr auto kTick = std::chrono::milliseconds(50);
constexpr auto kQuietMovement = std::chrono::milliseconds(500);
constexpr auto kDead = sdk::entity::type_hash("IsDeadFlagComponent");

constexpr std::uint64_t kNone = 0;

struct Target {
    std::uintptr_t actor = 0;
    std::uint64_t runtime = kNone;
    std::int64_t unique = 0;
    std::uint32_t identifier = sdk::entity::kNoEntity;
};

struct State {
    std::uintptr_t registry = 0;
    std::unordered_map<std::uint64_t, Vec3> server;
    Target active;
    std::optional<Vec3> last_snapshot;
    bool delaying = false;
    bool flush = false;
    Clock::time_point last_release{};
    Clock::time_point resume_at{};
    Clock::time_point last_movement{};
    Clock::time_point visible_until{};
    // the drawn position eases toward the newest server position over three ticks
    Vec3 current{};
    Vec3 target{};
    int steps = 0;
    Vec3 box_low{};
    Vec3 box_high{};
    Vec3 previous_low{};
    Vec3 previous_high{};
    bool shown = false;
    Clock::time_point ticked_at{};
};

std::mutex state_mutex;
State state;

BackTrack* module() {
    return client::feature::Manager::instance().enabled<BackTrack>();
}

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

bool read_vec(std::uintptr_t address, Vec3& value) {
    return sdk::entity::read_floats(address, value.data(), 3) && std::all_of(value.begin(), value.end(), [](float v) {
               return std::isfinite(v) && std::abs(v) < 3.0e7F;
           });
}

std::uint64_t runtime_of(sdk::Actor actor) {
    std::uint64_t runtime = kNone;
    return read(sdk::entity::find_component(actor, kRuntimeId, sizeof(runtime)), runtime) ? runtime : kNone;
}

bool position_of(sdk::Actor local, std::uint32_t identifier, Vec3& out) {
    return read_vec(sdk::entity::find_component(local, identifier, kStateVector, kStateVectorSize), out);
}

void reset_render(const Vec3& position) {
    state.current = state.target = position;
    state.steps = 0;
}

void reset_all() {
    state = {};
}

void hide_server_position(BackTrack& back_track) {
    state.visible_until = {};
    state.shown = false;
    back_track.publish(std::nullopt);
}

void use_world(sdk::Actor local, BackTrack& back_track) {
    const auto registry = sdk::entity::registry_of(local);
    if (registry != state.registry) {
        reset_all();
        state.registry = registry;
        state.flush = true;
        back_track.publish(std::nullopt);
    }
}

// the target's real box moved to where the server has it: the box keeps its offset from the position
bool server_box(std::uintptr_t local, const Vec3& position, Vec3& low, Vec3& high) {
    Vec3 here{};
    float real_low[3]{};
    float real_high[3]{};
    if (!position_of(sdk::Actor::from_address(local), state.active.identifier, here) ||
        !targeting::vanilla_box(local, state.active.identifier, real_low, real_high)) {
        return false;
    }
    for (int axis = 0; axis < 3; ++axis) {
        low[axis] = real_low[axis] - here[axis] + position[axis];
        high[axis] = real_high[axis] - here[axis] + position[axis];
    }
    return true;
}

// Distance to the near face along the ray through the box center, including short mobs below eye level.
float ray_distance(std::uintptr_t local, const Vec3& eye, const Vec3& position) {
    Vec3 low{};
    Vec3 high{};
    if (!server_box(local, position, low, high)) {
        return 0.0F;
    }
    const float direction_x = (low[0] + high[0]) * 0.5F - eye[0];
    const float direction_y = (low[1] + high[1]) * 0.5F - eye[1];
    const float direction_z = (low[2] + high[2]) * 0.5F - eye[2];
    float direction[3]{direction_x, direction_y, direction_z};
    const float length =
        std::sqrt(direction[0] * direction[0] + direction[1] * direction[1] + direction[2] * direction[2]);
    if (length < 1.0e-5F) {
        return 0.0F;
    }
    float near = 0.0F;
    float far = std::numeric_limits<float>::max();
    for (int axis = 0; axis < 3; ++axis) {
        direction[axis] /= length;
        const float lo = low[axis] - kRayGrow;
        const float hi = high[axis] + kRayGrow;
        if (std::abs(direction[axis]) < 1.0e-7F) {
            if (eye[axis] < lo || eye[axis] > hi) {
                return 0.0F;
            }
            continue;
        }
        float t1 = (lo - eye[axis]) / direction[axis];
        float t2 = (hi - eye[axis]) / direction[axis];
        if (t1 > t2) {
            std::swap(t1, t2);
        }
        near = std::max(near, t1);
        far = std::min(far, t2);
        if (near > far) {
            return 0.0F;
        }
    }
    return near;
}

void set_render_target(const Vec3& position) {
    state.target = position;
    state.steps = kInterpolationSteps;
}

// the newest server position this packet gives an entity, if it moves one. the server moving us, a hit on us or the
// target going away set `flush_now`: everything held goes through then
std::optional<std::pair<std::uint64_t, Vec3>> track(int id, std::uintptr_t packet, std::uint64_t self, bool& flush_now,
                                                    std::uintptr_t local) {
    std::uint64_t runtime = kNone;
    switch (id) {
    case kMovePlayer: {
        Vec3 position{};
        if (!read(packet + kPacketRuntimeId, runtime) ||
            !read_vec(packet + layout::MoveActor::MovePlayerPosition, position)) {
            return std::nullopt;
        }
        // the server placing us somewhere: like a position look, everything held goes through
        if (runtime == self) {
            flush_now = true;
            return std::nullopt;
        }
        state.server[runtime] = position;
        return std::pair{runtime, position};
    }
    case kMoveActorAbsolute: {
        Vec3 position{};
        if (!read(packet + kPacketRuntimeId, runtime) ||
            !read_vec(packet + layout::MoveActor::AbsolutePosition, position)) {
            return std::nullopt;
        }
        state.server[runtime] = position;
        return std::pair{runtime, position};
    }
    case kMoveActorDelta: {
        std::uint16_t flags = 0;
        if (!read(packet + kPacketRuntimeId, runtime) || !read(packet + layout::MoveActor::DeltaFlags, flags) ||
            (flags & 7) == 0) {
            return std::nullopt;
        }
        auto found = state.server.find(runtime);
        Vec3 position{};
        if (found != state.server.end()) {
            position = found->second;
        } else if ((flags & 7) != 7 &&
                   !(runtime == state.active.runtime && position_of(sdk::Actor::from_address(local), state.active.identifier, position))) {
            return std::nullopt;
        }
        for (int axis = 0; axis < 3; ++axis) {
            if ((flags & (1 << axis)) == 0)
                continue;
            float value = 0.0F;
            if (!read(packet + layout::MoveActor::DeltaPosition + axis * sizeof(float), value) ||
                !std::isfinite(value) || std::abs(value) >= 3.0e7F)
                return std::nullopt;
            position[axis] = value;
        }
        state.server[runtime] = position;
        return std::pair{runtime, position};
    }
    case kAddPlayer: {
        Vec3 position{};
        if (read(packet + layout::AddPlayer::RuntimeId, runtime) &&
            read_vec(packet + layout::AddPlayer::Position, position)) {
            state.server[runtime] = position;
        }
        return std::nullopt;
    }
    case kRemoveActor: {
        std::int64_t unique = 0;
        if (read(packet + layout::AddPlayer::RemoveUniqueId, unique) && state.active.runtime != kNone &&
            unique == state.active.unique) {
            state.server.erase(state.active.runtime);
            state.active = {};
            state.last_snapshot.reset();
            state.shown = false;
            flush_now = true;
        }
        return std::nullopt;
    }
    case kSetActorMotion:
        if (read(packet + kPacketRuntimeId, runtime) && runtime == self) {
            flush_now = true;
        }
        return std::nullopt;
    default:
        return std::nullopt;
    }
}

// every server packet, client thread, before its handler: hold it while the target moves away from us
incoming::Delay on_packet(int id, std::uintptr_t packet) {
    BackTrack* back_track = module();
    std::lock_guard lock(state_mutex);
    if (back_track == nullptr) {
        if (state.active.runtime != kNone || !state.server.empty()) {
            reset_all();
            return {.flush = true};
        }
        return {};
    }
    incoming::Delay delay;
    const std::uintptr_t local = sdk::actor::local_player().address();
    if (id == kStartGame || id == kChangeDimension) {
        reset_all();
        back_track->publish(std::nullopt);
        return {.flush = true};
    }
    use_world(sdk::Actor::from_address(local), *back_track);
    delay.flush = std::exchange(state.flush, false);
    if (local == 0) {
        state.active = {};
        hide_server_position(*back_track);
        return delay;
    }
    bool flush_now = false;
    const auto moved = track(id, packet, runtime_of(sdk::Actor::from_address(local)), flush_now, local);
    std::optional<Vec3> latest;
    if (moved && moved->first == state.active.runtime && state.active.runtime != kNone) {
        latest = moved->second;
        set_render_target(moved->second);
        state.last_movement = Clock::now();
    }
    if (flush_now || state.active.runtime == kNone) {
        delay.flush = delay.flush || flush_now;
        if (state.visible_until != Clock::time_point{}) {
            hide_server_position(*back_track);
        }
        return delay;
    }
    const auto now = Clock::now();
    if (state.last_release != Clock::time_point{} && now >= state.last_release) {
        state.resume_at = state.last_release + std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double, std::milli>(back_track->cooldown()));
        state.last_release = {};
    }
    if (latest) {
        Vec3 eye{};
        std::uint32_t self = 0;
        const bool positioned = read(local + kContextIdentifier, self) && position_of(sdk::Actor::from_address(local), self, eye);
        const double max_distance = back_track->target_distance();
        const bool out_of_range = max_distance > 0.0 && (!positioned || ray_distance(local, eye, *latest) > max_distance);
        if (out_of_range || now < state.resume_at) {
            if (state.last_release != Clock::time_point{}) {
                state.resume_at = now + std::chrono::duration_cast<Clock::duration>(
                    std::chrono::duration<double, std::milli>(back_track->cooldown()));
                state.last_release = {};
                delay.flush = true;
                hide_server_position(*back_track);
            }
            state.delaying = false;
            state.last_snapshot = latest;
            return delay;
        }
        if (state.last_snapshot && positioned) {
            state.delaying =
                ray_distance(local, eye, *latest) > ray_distance(local, eye, *state.last_snapshot) + 0.001F;
        } else {
            state.delaying = false;
        }
        state.last_snapshot = latest;
    }
    // only the target's own moves wait: holding everything delayed the server's latency pings and our movement
    // corrections too, which the hive reads as lag and flags even at 24-97ms
    if (!latest || (!state.delaying && now >= state.last_release)) {
        return delay;
    }
    // A movement toward us can stop extending the delay, but must still follow the earlier moves.
    if (state.delaying) {
        const auto requested = now + std::chrono::duration_cast<Clock::duration>(
            std::chrono::duration<double, std::milli>(back_track->latency()));
        state.last_release = std::max(state.last_release, requested);
    }
    delay.hold = true;
    delay.until = state.last_release;
    if (delay.until > now) {
        state.visible_until = delay.until;
    }
    return delay;
}

void on_attack(std::uintptr_t, std::uintptr_t target) {
    const auto target_ref = sdk::Actor::from_address(target);
    const auto local = sdk::actor::local_player().address();
    BackTrack* back_track = module();
    if (back_track == nullptr || local == 0 || target == 0 || target == local) {
        return;
    }
    Target attacked;
    attacked.actor = target;
    attacked.runtime = runtime_of(target_ref);
    read(sdk::entity::find_component(target_ref, kUniqueId, sizeof(attacked.unique)), attacked.unique);
    Vec3 position{};
    if (!read(target + kContextIdentifier, attacked.identifier) || attacked.identifier == sdk::entity::kNoEntity ||
        (attacked.runtime == kNone && sdk::world::world_kind(sdk::LocalPlayer::from_address(local)) != sdk::world::WorldKind::local) ||
        sdk::entity::registry_of(target_ref) != sdk::entity::registry_of(sdk::Actor::from_address(local)) ||
        !position_of(sdk::Actor::from_address(local), attacked.identifier, position)) {
        return;
    }
    std::lock_guard lock(state_mutex);
    use_world(sdk::Actor::from_address(local), *back_track);
    if (attacked.actor == state.active.actor && attacked.runtime == state.active.runtime)
        return;
    state.active = attacked;
    if (attacked.runtime != kNone)
        position = state.server.try_emplace(attacked.runtime, position).first->second;
    reset_render(position);
    state.last_snapshot = state.current;
    state.last_release = {};
    state.resume_at = {};
    state.last_movement = {};
    state.delaying = false;
    hide_server_position(*back_track);
    state.flush = true;
}

// every client tick: step the drawn position and hand the box to the module
void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto local = local_player_ref.address();
    incoming::drain_timed(local);
    BackTrack* back_track = module();
    if (back_track == nullptr) {
        return;
    }
    const auto now = Clock::now();
    std::optional<BackTrack::Shown> shown;
    {
        std::lock_guard lock(state_mutex);
        use_world(player_actor, *back_track);
        if (now - state.ticked_at < kTick) {
            return;
        }
        state.ticked_at = now;
        const auto actor = state.active.actor ? sdk::actor::actor_of(player_actor, state.active.identifier).address() : 0;
        Vec3 live_low{};
        Vec3 live_high{};
        Vec3 live_position{};
        if (actor == 0 || actor != state.active.actor || sdk::entity::has_component(sdk::Actor::from_address(actor), kDead) ||
            !position_of(player_actor, state.active.identifier, live_position) ||
            !targeting::vanilla_box(local, state.active.identifier, live_low.data(), live_high.data())) {
            if (state.active.runtime != kNone) {
                state.server.erase(state.active.runtime);
                state.flush = true;
            }
            state.active = {};
            hide_server_position(*back_track);
            return;
        } else {
            // Solo worlds can advance an actor without a serialized movement update for the client.
            if (now - state.last_movement >= kQuietMovement &&
                sdk::world::world_kind(local_player_ref) == sdk::world::WorldKind::local && state.target != live_position) {
                if (state.active.runtime != kNone)
                    state.server[state.active.runtime] = live_position;
                state.last_snapshot = live_position;
                set_render_target(live_position);
            }
            if (state.steps > 0) {
                for (int axis = 0; axis < 3; ++axis) {
                    state.current[axis] += (state.target[axis] - state.current[axis]) / static_cast<float>(state.steps);
                }
                --state.steps;
            }
            if (now >= state.visible_until) {
                if (state.visible_until != Clock::time_point{}) {
                    hide_server_position(*back_track);
                }
                return;
            }
            Vec3 low{}, high{}, live_center{};
            for (int axis = 0; axis < 3; ++axis) {
                const float shift = state.current[axis] - live_position[axis];
                low[axis] = live_low[axis] + shift;
                high[axis] = live_high[axis] + shift;
                live_center[axis] = (live_low[axis] + live_high[axis]) * 0.5F;
            }
            const float width = std::max(high[0] - low[0], high[2] - low[2]) + kBorder;
            const float height = high[1] - low[1];
            const float middle[2]{(low[0] + high[0]) * 0.5F, (low[2] + high[2]) * 0.5F};
            const Vec3 box_low{middle[0] - width * 0.5F, low[1] + kLift, middle[1] - width * 0.5F};
            const Vec3 box_high{middle[0] + width * 0.5F, low[1] + kLift + height, middle[1] + width * 0.5F};
            if (!state.shown) {
                state.box_low = box_low;
                state.box_high = box_high;
            }
            state.previous_low = state.box_low;
            state.previous_high = state.box_high;
            state.box_low = box_low;
            state.box_high = box_high;
            state.shown = true;
            shown = BackTrack::Shown{state.previous_low, state.previous_high, state.box_low, state.box_high,
                                    state.active.actor, live_center, now, state.visible_until};
        }
        back_track->publish(shown);
    }
}

void install() {
    incoming::add_timed_policy(&on_packet);
    game_mode::listen_attack(&on_attack);
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    reset_all();
}

}

const Registration registration{install, nullptr, remove};

}
