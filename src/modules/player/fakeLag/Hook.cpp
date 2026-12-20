#include "engine/sdk/actor/Movement.hpp"
#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/player/fakeLag/FakeLag.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "modules/player/blink/Hook.hpp"
#include "engine/hook/packetSend/PacketSend.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/math/Angle.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <chrono>
#include <cmath>
#include <cstdint>
#include <deque>
#include <mutex>
#include <array>
#include <optional>
#include <random>

namespace bigtittes::engine::hook::impl::fake_lag {
namespace {

using client::feature::impl::player::FakeLag;
using Clock = std::chrono::steady_clock;

constexpr std::uint32_t kHurtTime = sdk::entity::type_hash("MobHurtTimeComponent");
using namespace sdk::entity::component;
constexpr float kRadians = logic::kRadiansPerDegree;
// dynamic: how far the crosshair target is looked for
constexpr float kTargetRange = 10.0F;
// hurt ticks left at which a hit is expected to land; bedrock counts hurt time down from 10
constexpr int kExpectedHurtTicks = 2;
constexpr auto kAttackGap = std::chrono::milliseconds(250);
constexpr auto kPlaceCooldown = std::chrono::milliseconds(500);
constexpr auto kMovementCatchUp = std::chrono::milliseconds(90);

struct Timed {
    packet_send::Outgoing packet;
    Clock::time_point at{};
};

// packets go out from the game thread and the network thread both; every queue below is only touched under this
// (recursive: a resend can come back through the send hook)
std::recursive_mutex queue_mutex;
std::deque<Timed> latency_queue;
std::deque<packet_send::Outgoing> repel_queue;
Clock::time_point repel_deadline{};
std::uintptr_t target = 0;
// the actor the attack call is about to send a hit on, until that hit's transaction goes out
std::uintptr_t attacking = 0;
std::uintptr_t queued_player = 0;

struct Dynamic {
    packet_send::Outgoing packet;
    Clock::time_point at{};
    bool offset_applied = false;
};

std::deque<Dynamic> dynamic_queue;
Clock::time_point last_attack{};
Clock::time_point place_cooldown{};
std::optional<std::array<float, 3>> last_position;

FakeLag* module() {
    return client::feature::Manager::instance().enabled<FakeLag>();
}

int hurt_time(std::uintptr_t actor) {
    std::int32_t value = 0;
    return actor != 0 &&
            sdk::entity::read_bytes(sdk::entity::find_component(sdk::Actor::from_address(actor), kHurtTime, sizeof(value)), &value, sizeof(value))
        ? value
        : 0;
}

void flush_latency(bool force, double delay) {
    const auto due =
        Clock::now() - std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(delay));
    while (!latency_queue.empty() && (force || latency_queue.front().at <= due)) {
        packet_send::resend(latency_queue.front().packet);
        latency_queue.pop_front();
    }
}

void flush_repel() {
    for (const packet_send::Outgoing& packet : repel_queue) {
        packet_send::resend(packet);
    }
    repel_queue.clear();
    if (auto* fake_lag = client::feature::Manager::instance().find<FakeLag>()) {
        fake_lag->set_holding(false);
    }
}

void flush_dynamic(bool force) {
    const auto now = Clock::now();
    while (!dynamic_queue.empty() && (force || dynamic_queue.front().at <= now)) {
        packet_send::resend(dynamic_queue.front().packet);
        dynamic_queue.pop_front();
    }
}

bool release_one() {
    if (dynamic_queue.empty()) {
        return false;
    }
    packet_send::resend(dynamic_queue.front().packet);
    dynamic_queue.pop_front();
    return true;
}

Clock::duration millis(double value) {
    return std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(value));
}

// the nearest entity whose box the view ray crosses within range, like the crosshair would pick
std::optional<hook::targeting::Target> crosshair_target(sdk::Actor player, const float* eye) {
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return std::nullopt;
    }
    const float pitch = rotation[0] * kRadians;
    const float yaw = rotation[1] * kRadians;
    const float direction[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    std::array<hook::targeting::Target, hook::targeting::max_targets> targets{};
    const std::size_t count = hook::targeting::living(player.address(), targets);
    std::optional<hook::targeting::Target> best;
    float best_distance = kTargetRange;
    for (std::size_t index = 0; index < count; ++index) {
        float near = 0.0F;
        float far = kTargetRange;
        bool crosses = true;
        for (int axis = 0; axis < 3 && crosses; ++axis) {
            if (std::abs(direction[axis]) < 1.0e-6F) {
                crosses = eye[axis] >= targets[index].low[axis] && eye[axis] <= targets[index].high[axis];
                continue;
            }
            float t0 = (targets[index].low[axis] - eye[axis]) / direction[axis];
            float t1 = (targets[index].high[axis] - eye[axis]) / direction[axis];
            if (t0 > t1) {
                std::swap(t0, t1);
            }
            near = std::max(near, t0);
            far = std::min(far, t1);
            crosses = near <= far;
        }
        if (crosses && near < best_distance) {
            best_distance = near;
            best = targets[index];
        }
    }
    return best;
}

float distance(const float* a, const float* b) {
    return std::sqrt((a[0] - b[0]) * (a[0] - b[0]) + (a[1] - b[1]) * (a[1] - b[1]) + (a[2] - b[2]) * (a[2] - b[2]));
}

// offset spacing: queued packets not yet spaced go out offset apart from now, the new one after them;
// with no offset everything held leaves now and so does the new one
bool offset_send(FakeLag& fake_lag, const packet_send::Outgoing& packet) {
    const auto offset = millis(fake_lag.transmission_offset());
    if (fake_lag.transmission_offset() <= 0.0) {
        flush_dynamic(true);
        return false;
    }
    const auto now = Clock::now();
    Clock::duration accumulated{};
    for (Dynamic& entry : dynamic_queue) {
        accumulated += offset;
        if (!entry.offset_applied) {
            entry.at = now + accumulated;
            entry.offset_applied = true;
        }
    }
    dynamic_queue.push_back({packet, now + accumulated + offset, true});
    return true;
}

bool dynamic(FakeLag& fake_lag, const packet_send::Outgoing& packet, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    flush_dynamic(false);
    float state[9]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_ref, kStateVector, kStateVectorSize), state, 9)) {
        return false;
    }
    const bool movement = packet.id == packet_send::player_auth_input;
    // the reference snapshots the position before deciding, so the comparison below sees this packet's own position
    if (movement) {
        last_position = std::array<float, 3>{state[0], state[1], state[2]};
    }
    const auto target = crosshair_target(player_ref, state);
    const auto now = Clock::now();
    if (packet.id == packet_send::inventory_transaction && attacking != 0) {
        const int hurt = hurt_time(attacking);
        attacking = 0;
        if (hurt <= kExpectedHurtTicks) {
            if (now - last_attack > kAttackGap) {
                if (release_one()) {
                    return false;
                }
            } else {
                last_attack = now;
            }
        } else if (hurt <= kExpectedHurtTicks + 1 && release_one()) {
            return false;
        }
    } else if (packet.id == packet_send::inventory_transaction) {
        place_cooldown = now + kPlaceCooldown;
        return offset_send(fake_lag, packet);
    } else {
        const float fall = sdk::actor::fall_distance(player_ref);
        if (place_cooldown > now || (!sdk::entity::has_component(player_ref, kOnGround) && fall > 3.0F)) {
            return offset_send(fake_lag, packet);
        }
    }
    if (!target) {
        return offset_send(fake_lag, packet);
    }
    if (movement && last_position &&
        distance(last_position->data(), target->position) < distance(state, target->position) - 0.03F) {
        return offset_send(fake_lag, packet);
    }
    // the delay, but never more than 90ms after the newest held movement packet so position doesn't fall too far behind
    Clock::time_point send_at = now + millis(fake_lag.delay());
    Clock::time_point last_movement = now;
    for (const Dynamic& entry : dynamic_queue) {
        if (entry.packet.id == packet_send::player_auth_input) {
            last_movement = entry.at;
        }
    }
    send_at = std::min(last_movement + kMovementCatchUp, send_at);
    dynamic_queue.push_back({packet, send_at, false});
    return true;
}

// latency: every packet waits out the delay, in order; whatever is due goes first
bool latency(FakeLag& fake_lag, const packet_send::Outgoing& packet) {
    flush_latency(false, fake_lag.delay());
    latency_queue.push_back({packet, Clock::now()});
    return true;
}

// repel: a hit on a target that's still hurt starts holding everything for delay + up to 100ms; a later hit, the
// deadline, or the target nearly recovered lets it all out
bool repel(FakeLag& fake_lag, const packet_send::Outgoing& packet) {
    const bool hit = packet.id == packet_send::inventory_transaction && attacking != 0;
    if (!repel_queue.empty()) {
        repel_queue.push_back(packet);
        if (Clock::now() >= repel_deadline || hit || hurt_time(target) <= 1) {
            flush_repel();
        }
        attacking = hit ? 0 : attacking;
        return true;
    }
    if (!hit) {
        return false;
    }
    target = attacking;
    attacking = 0;
    static std::mt19937 random{std::random_device{}()};
    const double delay = fake_lag.delay() + static_cast<double>(std::uniform_int_distribution<int>(0, 99)(random));
    const int hurt = hurt_time(target);
    if (hurt > 0 && hurt <= static_cast<int>(std::ceil(delay / 50.0))) {
        repel_queue.push_back(packet);
        repel_deadline = Clock::now() +
            std::chrono::duration_cast<Clock::duration>(std::chrono::duration<double, std::milli>(delay));
        fake_lag.set_holding(true);
        return true;
    }
    return false;
}

bool on_send(const packet_send::Outgoing& packet) {
    std::lock_guard lock(queue_mutex);
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (player != queued_player) {
        latency_queue.clear();
        repel_queue.clear();
        dynamic_queue.clear();
        last_position.reset();
        queued_player = player;
    }
    FakeLag* fake_lag = module();
    // blink holds everything itself; lagging its packets here would leave it nothing to choke
    if (fake_lag == nullptr || player == 0 || blink::holding()) {
        flush_latency(true, 0.0);
        flush_repel();
        flush_dynamic(true);
        return false;
    }
    if (fake_lag->dynamic()) {
        flush_latency(true, 0.0);
        flush_repel();
        return dynamic(*fake_lag, packet, player);
    }
    flush_dynamic(true);
    if (fake_lag->repel()) {
        flush_latency(true, 0.0);
        return repel(*fake_lag, packet);
    }
    flush_repel();
    return latency(*fake_lag, packet);
}

void on_attack(std::uintptr_t, std::uintptr_t actor) {
    std::lock_guard lock(queue_mutex);
    attacking = actor;
}

void install() {
    packet_send::listen_send(&on_send);
    game_mode::listen_attack(&on_attack);
}

}

const Registration registration{install, nullptr, nullptr};

}
