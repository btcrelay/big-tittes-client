#include "engine/hook/camera/Transform.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>

namespace bigtittes::engine::hook::camera_transform {
namespace {

constexpr std::size_t kMaxListeners = 8;
constexpr std::uint32_t kRenderCamera = sdk::entity::type_hash("MinecraftCamera::RenderCameraComponent");
constexpr std::uint32_t kCamera = sdk::entity::type_hash("MinecraftCamera::CameraComponent");

Detour tick_hook;
std::array<std::atomic<TransformListener>, kMaxListeners> listeners{};
std::atomic_bool clipping_blocks{false};

bool finite(const float* values, int count) {
    return std::all_of(values, values + count, [](float value) {
        return std::isfinite(value) && std::abs(value) < 3.0e7F;
    });
}

bool read(std::uintptr_t registry, Transform& camera) {
    camera.identifier = sdk::entity::last_with(registry, kRenderCamera);
    camera.address =
        sdk::entity::component_in(registry, camera.identifier, kCamera, layout::DebugCamera::TransformSize);
    return camera.address != 0 &&
        sdk::entity::read_floats(camera.address + layout::DebugCamera::Rotation, camera.rotation, 4) &&
        sdk::entity::read_floats(camera.address + layout::DebugCamera::Position, camera.position, 3) &&
        finite(camera.rotation, 4) && finite(camera.position, 3);
}

// DebugCameraSystem ticks right after the frame's camera transforms are built
void on_tick(std::uintptr_t system, std::uintptr_t second, std::uintptr_t third, std::uintptr_t fourth) {
    tick_hook.call<void>(system, second, third, fourth);
    if (!sdk::actor::local_player())
        return;
    std::uintptr_t registry = 0;
    Transform camera;
    if (system == 0 ||
        !sdk::entity::read_bytes(system + layout::DebugCamera::SystemRegistry, &registry, sizeof(registry)) ||
        !read(registry, camera)) {
        if (!read(sdk::entity::registry_of(sdk::as_actor(sdk::actor::local_player())), camera))
            return;
    }
    for (auto& listener : listeners) {
        if (TransformListener callback = listener.load(std::memory_order_acquire))
            callback(camera);
    }
}

void install() {
    if constexpr (layout::DebugCamera::TransformSize == 0) {
        return;
    }
    if (tick_hook) {
        tick_hook.enable();
    } else if (auto* site = memory::resolve<void>(offsets::DebugCameraSystem::Tick)) {
        tick_hook.attach(site, reinterpret_cast<void*>(&on_tick));
    }
}

void remove() {
    if (tick_hook)
        tick_hook.disable();
}

}

void listen_transform(TransformListener listener) {
    for (auto& slot : listeners) {
        TransformListener expected = nullptr;
        if (slot.load() == listener || slot.compare_exchange_strong(expected, listener))
            return;
    }
}

void set_clipping(bool clipping) {
    clipping_blocks.store(clipping, std::memory_order_relaxed);
}

bool clipping() {
    return clipping_blocks.load(std::memory_order_relaxed);
}

void write_rotation(const Transform& camera, const float* rotation) {
    sdk::entity::write_bytes(camera.address + layout::DebugCamera::Rotation, rotation, sizeof(float) * 4);
}

void write_position(const Transform& camera, const float* position) {
    sdk::entity::write_bytes(camera.address + layout::DebugCamera::Position, position, sizeof(float) * 3);
}

constexpr float kRadiansPerDegree = 3.14159265F / 180.0F;

void angles_of(const float* q, float& yaw, float& pitch) {
    const float forward_x = (q[0] * q[2] + q[1] * q[3]) * -2.0F;
    const float forward_y = (q[2] * q[1] - q[3] * q[0]) * -2.0F;
    const float forward_z = 1.0F - 2.0F * (q[0] * q[0] + q[1] * q[1]);
    const float length = std::sqrt(forward_x * forward_x + forward_y * forward_y + forward_z * forward_z);
    if (length > 0.0001F) {
        yaw = std::atan2(-forward_x, -forward_z) / kRadiansPerDegree;
        pitch = std::asin(std::clamp(-forward_y / length, -1.0F, 1.0F)) / kRadiansPerDegree;
    }
}

// yaw about the up axis (from behind, 180 - yaw) times pitch about the side axis, as glm's {x, y, z, w}
void rotation_of(float yaw, float pitch, float* q) {
    const float half_yaw = (180.0F - yaw) * kRadiansPerDegree * 0.5F;
    const float half_pitch = -pitch * kRadiansPerDegree * 0.5F;
    const float sy = std::sin(half_yaw);
    const float cy = std::cos(half_yaw);
    const float sp = std::sin(half_pitch);
    const float cp = std::cos(half_pitch);
    q[0] = sp * cy;
    q[1] = cp * sy;
    q[2] = -sy * sp;
    q[3] = cp * cy;
}

// same reading as Freecam's angles: yaw = atan2(-x, -z) and pitch = asin(-y) of this vector give the look, so the
// look direction itself is {x, y, -z}
void forward_of(const float* q, float* forward) {
    forward[0] = (q[0] * q[2] + q[1] * q[3]) * -2.0F;
    forward[1] = (q[2] * q[1] - q[3] * q[0]) * -2.0F;
    forward[2] = -(1.0F - 2.0F * (q[0] * q[0] + q[1] * q[1]));
    const float length = std::sqrt(forward[0] * forward[0] + forward[1] * forward[1] + forward[2] * forward[2]);
    if (length > 1.0e-4F) {
        for (int axis = 0; axis < 3; ++axis)
            forward[axis] /= length;
    }
}

const Registration registration{install, nullptr, remove};

}
