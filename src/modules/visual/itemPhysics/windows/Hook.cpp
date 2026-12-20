#include "engine/sdk/Offsets.hpp"

#if defined(BIGTITTES_ITEM_PHYSICS)

#include "modules/Manager.hpp"
#include "modules/visual/itemPhysics/ItemPhysics.hpp"
#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/entity/Components.hpp"

#include <safetyhook.hpp>

#include <algorithm>
#include <array>
#include <cmath>
#include <numbers>

namespace bigtittes::engine::hook::impl::item_physics {
namespace {

using client::feature::impl::visual::ItemPhysics;
namespace entity = sdk::entity;
namespace render_layout = layout::ItemActorRenderer;

constexpr float kPi = std::numbers::pi_v<float>;
constexpr float kTurn = 2.0F * kPi;
constexpr float kSettleTicks = 4.0F;

struct Pose {
    float yaw = 0.0F;
    float pitch = 0.0F;
    float roll = 0.0F;
};

struct Track {
    std::uintptr_t actor = 0;
    std::uintptr_t registry = 0;
    std::uint32_t id = 0;
    int age = -1;
    float transition = 0.0F;
    bool grounded = false;
    Pose start;
    Pose pose;
};

using Column = std::array<float, 4>;
using Matrix = std::array<Column, 4>;

Mid pose_hook;
std::uintptr_t draw_stack = 0;
// Indexed by entity slot so rendering a pile never allocates.
thread_local std::array<Track, 2048> tracks;

float wrap(float angle) {
    return std::remainder(angle, kTurn);
}

Pose pose_at(Track& track, bool grounded, bool block, float time, bool fresh) {
    const auto seed = (track.id * 0x9E3779B9U) >> 16;
    const float heading = static_cast<float>(seed) * (kTurn / 65536.0F);
    const float direction = (seed & 1U) != 0 ? 1.0F : -1.0F;
    const float rest_pitch = block ? 0.0F : -kPi / 2.0F;
    if (fresh) {
        track.pose = track.start = {heading, rest_pitch, 0.0F};
        track.transition = grounded ? time - kSettleTicks : 0.0F;
    } else if (grounded != track.grounded) {
        track.start = track.pose;
        track.transition = time;
    }

    const float elapsed = std::max(0.0F, time - track.transition);
    track.grounded = grounded;
    if (!grounded) {
        return {wrap(track.start.yaw + direction * 0.12F * elapsed),
                wrap(track.start.pitch + direction * (0.27F + (seed % 7) * 0.015F) * elapsed),
                wrap(track.start.roll + 0.16F * elapsed)};
    }

    const float remaining = 1.0F - std::min(elapsed / kSettleTicks, 1.0F);
    const float decay = remaining * remaining * remaining;
    return {track.start.yaw + direction * 0.16F * (1.0F - decay),
            rest_pitch + wrap(track.start.pitch - rest_pitch) * decay, wrap(track.start.roll) * decay};
}

void rotate(Column& first, Column& second, float sine, float cosine) {
    const Column before = first;
    for (std::size_t row = 0; row < first.size(); ++row) {
        first[row] = before[row] * cosine + second[row] * sine;
        second[row] = second[row] * cosine - before[row] * sine;
    }
}

void apply_pose(Matrix& matrix, const Pose& pose, bool block, float scale) {
    const float pitch_sin = std::sin(pose.pitch);
    const float pitch_cos = std::cos(pose.pitch);
    const float roll_sin = std::sin(pose.roll);
    const float roll_cos = std::cos(pose.roll);
    // Lift by the rotated model's approximate vertical half-extent. The native pivot is centered.
    const float depth = block ? 0.125F : 0.016F;
    const float half_height =
        0.125F * (std::abs(pitch_cos * roll_sin) + std::abs(pitch_cos * roll_cos)) + depth * std::abs(pitch_sin);
    const float lift = half_height * scale + 0.004F;
    for (std::size_t row = 0; row < matrix[3].size(); ++row)
        matrix[3][row] += matrix[1][row] * lift;

    for (std::size_t axis = 0; axis < 3; ++axis) {
        for (auto& value : matrix[axis])
            value *= scale;
    }

    rotate(matrix[2], matrix[0], std::sin(pose.yaw), std::cos(pose.yaw));
    rotate(matrix[1], matrix[2], pitch_sin, pitch_cos);
    rotate(matrix[0], matrix[1], roll_sin, roll_cos);
}

void animate(Registers& registers) {
    const auto* feature = client::feature::Manager::instance().enabled<ItemPhysics>();
    if (feature == nullptr)
        return;

    auto& context = *static_cast<safetyhook::Context*>(registers.native());
    const auto actor = context.rbx;
    auto* matrix = reinterpret_cast<Matrix*>(context.r15);
    if (!actor || matrix == nullptr)
        return;

    std::uintptr_t registry = 0;
    std::uint32_t id = entity::kNoEntity;
    int age = 0;
    if (!entity::read_bytes(actor + layout::Lookup::ContextRegistry, &registry, sizeof(registry)) || !registry ||
        !entity::read_bytes(actor + layout::Lookup::ContextIdentifier, &id, sizeof(id)) || id == entity::kNoEntity ||
        !entity::read_bytes(actor + render_layout::Age, &age, sizeof(age)) || age < 0)
        return;

    // Same 3D block check as vanilla. Both values are initialized before the hook site.
    const auto block_model = *reinterpret_cast<const std::uintptr_t*>(context.rbp + render_layout::Block);
    const bool block = *reinterpret_cast<const unsigned char*>(context.rbp + render_layout::NoBlock) == 0 &&
        block_model != 0 &&
        (*reinterpret_cast<const unsigned char*>(block_model + render_layout::BlockRenderFlags) & 1) == 0;
    const float time = static_cast<float>(age) + std::clamp(context.xmm6.f32[0], 0.0F, 1.0F);
    auto& track = tracks[id % tracks.size()];
    const bool fresh =
        track.actor != actor || track.registry != registry || track.id != id || age < track.age || age - track.age > 10;
    const bool grounded =
        fresh || age != track.age ? entity::has_component(sdk::Actor::from_address(actor), entity::component::kOnGround) : track.grounded;
    if (fresh)
        track = {.actor = actor, .registry = registry, .id = id};
    track.age = age;
    track.pose = pose_at(track, grounded, block, time, fresh);

    apply_pose(*matrix, track.pose, block, feature->scale());
    context.rip = draw_stack;
}

void install() {
    draw_stack = reinterpret_cast<std::uintptr_t>(memory::resolve<void>(offsets::ItemActorRenderer::DrawStack));
    if (draw_stack && !pose_hook)
        pose_hook.attach<animate>(memory::resolve<void>(offsets::ItemActorRenderer::Animate));
}

void remove() {
    pose_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}

#endif
