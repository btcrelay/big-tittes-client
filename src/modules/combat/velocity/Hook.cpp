#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/velocity/Velocity.hpp"
#include "engine/math/Angle.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/Packet.hpp"
#include "engine/abi/Call.hpp"

#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>

namespace bigtittes::engine::hook::impl::velocity {
namespace {

using client::feature::impl::combat::Velocity;
using Clock = std::chrono::steady_clock;

constexpr int kSetActorMotion = 0x28;
constexpr std::uintptr_t kMotionRuntimeId = 0x30;
constexpr std::uintptr_t kMotion = 0x38;
constexpr std::uint32_t kRuntimeId = sdk::entity::type_hash("RuntimeIDComponent");
constexpr std::uint32_t kPlayer = sdk::entity::type_hash("PlayerComponent");
using namespace sdk::entity::component;
constexpr std::uint32_t kWasInWater = sdk::entity::type_hash("WasInWaterFlagComponent");
constexpr std::size_t kMaxPlayers = 128;
constexpr float kFacingRange = 6.0F;
constexpr float kFacingAngle = 60.0F;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr auto kGameTick = std::chrono::milliseconds(50);

using logic::wrap_degrees;
using sdk::network::SharedPacket;

Detour hook;

std::mutex pending_mutex;
bool pending = false;
bool pending_vertical = false;
int pending_ticks = 0;
Clock::time_point pending_tick{};

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

float yaw_toward(const float* from, const float* to) {
    return std::atan2(-(to[0] - from[0]), to[2] - from[2]) * kRadians;
}

Velocity::Facing facing(sdk::Actor player) {
    Velocity::Facing result;
    float position[3]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player, kStateVector, kStateVectorSize), position, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return result;
    }
    std::array<sdk::entity::Found, kMaxPlayers> players{};
    const std::size_t count = sdk::entity::each_with(player, kPlayer, kStateVector, kStateVectorSize, players);
    for (std::size_t index = 0; index < count; ++index) {
        float other[3]{};
        if (!sdk::entity::read_floats(players[index].component, other, 3)) {
            continue;
        }
        const float dx = other[0] - position[0];
        const float dy = other[1] - position[1];
        const float dz = other[2] - position[2];
        if (std::sqrt(dx * dx + dy * dy + dz * dz) >= kFacingRange) {
            continue;
        }
        if (std::abs(wrap_degrees(yaw_toward(position, other) - rotation[1])) < kFacingAngle) {
            result.player_facing_target = true;
        }
        float other_rotation[2]{};
        const std::uintptr_t turn =
            sdk::entity::find_component(player, players[index].identifier, kActorRotation, kActorRotationSize);
        if (sdk::entity::read_floats(turn, other_rotation, 2) &&
            std::abs(wrap_degrees(yaw_toward(other, position) - other_rotation[1])) < kFacingAngle) {
            result.target_facing_player = true;
        }
    }
    return result;
}

bool read_floats_motion(std::uintptr_t packet, float* motion) {
    return sdk::entity::read_floats(packet + kMotion, motion, 3);
}

bool skip(sdk::Actor player, const Velocity& velocity) {
    return !player || (velocity.water_check() && sdk::entity::has_component(player, kWasInWater));
}

void adjust(std::uintptr_t packet) {
    const std::uintptr_t player = sdk::actor::local_player().address();
    std::uint64_t target = 0;
    std::uint64_t self = 0;
    if (player == 0 || !read(packet + kMotionRuntimeId, target) ||
        !read(sdk::entity::find_component(sdk::Actor::from_address(player), kRuntimeId, sizeof(self)), self) || target != self || self == 0) {
        return;
    }
    float received[3]{};
    if (read_floats_motion(packet, received)) {
        sdk::actor::note_local_motion(received);
    }
    sdk::actor::note_local_knockback();
    auto* velocity = client::feature::Manager::instance().find<Velocity>();
    if (velocity == nullptr || !velocity->is_enabled() || skip(sdk::Actor::from_address(player), *velocity)) {
        return;
    }
    float motion[3]{};
    if (!sdk::entity::read_floats(packet + kMotion, motion, 3)) {
        return;
    }
    Velocity::Scale scale;
    switch (velocity->decide(facing(sdk::Actor::from_address(player)), scale)) {
    case Velocity::Action::keep:
        return;
    case Velocity::Action::delay: {
        std::lock_guard lock(pending_mutex);
        pending = true;
        pending_vertical = motion[1] != 0.0F;
        pending_ticks = velocity->delay_ticks();
        pending_tick = Clock::now();
        return;
    }
    case Velocity::Action::scale:
        break;
    }
    const float scaled[3]{static_cast<float>(motion[0] * scale.horizontal),
                          static_cast<float>(motion[1] * scale.vertical),
                          static_cast<float>(motion[2] * scale.horizontal)};
    sdk::entity::write_bytes(packet + kMotion, scaled, sizeof(scaled));
    sdk::actor::note_local_motion(scaled);
}

void handle(void* dispatcher, void* source, void* callback, SharedPacket* shared) {
    if (shared != nullptr && shared->packet != nullptr) {
        adjust(reinterpret_cast<std::uintptr_t>(shared->packet));
    }
    hook.call<void>(dispatcher, source, callback, shared);
}

void tick() {
    auto* velocity = client::feature::Manager::instance().find<Velocity>();
    const std::uintptr_t player = sdk::actor::local_player().address();
    std::lock_guard lock(pending_mutex);
    if (!pending) {
        return;
    }
    if (velocity == nullptr || !velocity->is_enabled() || skip(sdk::Actor::from_address(player), *velocity)) {
        pending = false;
        return;
    }
    const auto now = Clock::now();
    for (; pending && now - pending_tick >= kGameTick; pending_tick += kGameTick) {
        if (pending_ticks > 0) {
            --pending_ticks;
            continue;
        }
        const std::uintptr_t delta =
            sdk::entity::find_component(sdk::Actor::from_address(player), kStateVector, kStateVectorSize) + kStateVectorDelta;
        float motion[3]{};
        if (delta != kStateVectorDelta && sdk::entity::read_floats(delta, motion, 3)) {
            const auto scale = velocity->reduced();
            motion[0] = static_cast<float>(motion[0] * scale.horizontal);
            motion[2] = static_cast<float>(motion[2] * scale.horizontal);
            if (pending_vertical && motion[1] > 0.0F) {
                motion[1] = static_cast<float>(motion[1] * scale.vertical);
            }
            sdk::entity::write_bytes(delta, motion, sizeof(motion));
        }
        pending = false;
    }
}

void install() {
    if (hook) {
        return;
    }
    if (const std::uintptr_t function = sdk::network::handle_function(kSetActorMotion)) {
        hook.attach(reinterpret_cast<void*>(function), reinterpret_cast<void*>(&handle));
    }
}

void remove() {
    hook.detach();
}

}

const Registration registration{install, tick, remove};

}
