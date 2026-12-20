#include "engine/sdk/Offsets.hpp"

#if defined(BIGTITTES_BLOCK_HIT)

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/firstPerson/View.hpp"
#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "modules/Manager.hpp"
#include "modules/visual/blockHit/BlockHit.hpp"
#include "platform/Input.hpp"
#include "platform/Log.hpp"
#include "rendering/Overlay.hpp"

#include <safetyhook.hpp>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <numbers>

namespace bigtittes::engine::hook::impl::block_hit {
namespace {

using client::feature::impl::visual::BlockHit;
using Column = std::array<float, 4>;
using Matrix = std::array<Column, 4>;

constexpr float kRadians = std::numbers::pi_v<float> / 180.0F;
constexpr auto kHandheldItemRenderState = sdk::entity::type_hash("HandheldItemRenderState");
constexpr std::size_t kHandheldStateSize = 0x150;
constexpr std::uintptr_t kEquipProgress = 0x9C;
constexpr std::uintptr_t kAnimationActor = 0xC0;
constexpr std::uintptr_t kAnimationContext = 0x128;
constexpr std::uintptr_t kGeometryList = 0x330;
constexpr std::uintptr_t kGeometryBones = 0x18;
constexpr std::uintptr_t kBoneStride = 0xF0;
constexpr std::uintptr_t kBoneName = 0x8;
constexpr std::uintptr_t kBoneRotation = 0x8C;
constexpr std::uint64_t kRightArm = 0x1156C640DA03ACC9;

struct FirstPersonPose {
    std::uintptr_t frame = 0;
    std::uintptr_t destination = 0;
    Matrix matrix{};
};

struct Bones {
    std::uintptr_t begin = 0;
    std::uintptr_t end = 0;
};

using ArmAngles = std::array<float, 2>;

struct ArmEdit {
    std::uintptr_t address = 0;
    ArmAngles original{};
    ArmAngles blocked{};
};

struct ThirdPersonPose {
    std::uintptr_t animation = 0;
    std::array<ArmEdit, 16> arms{};
    std::size_t count = 0;
};

Mid capture_hook;
Mid first_person_hook;
Detour animation_hook;
thread_local FirstPersonPose first_person_pose;
thread_local std::array<ThirdPersonPose, 4> third_person_poses;
thread_local std::uintptr_t third_person_player = 0;

bool block_requested() {
    return client::feature::Manager::instance().enabled<BlockHit>() != nullptr &&
        platform::input::held(platform::input::Action::use) && !rendering::is_menu_visible() &&
        rendering::is_game_cursor_locked();
}

void rotate(Column& first, Column& second, float angle) {
    const auto before = first;
    const float sine = std::sin(angle);
    const float cosine = std::cos(angle);
    for (std::size_t row = 0; row < before.size(); ++row) {
        first[row] = before[row] * cosine + second[row] * sine;
        second[row] = second[row] * cosine - before[row] * sine;
    }
}

void translate(Matrix& matrix, float x, float y, float z) {
    for (std::size_t row = 0; row < matrix[3].size(); ++row) {
        matrix[3][row] += x * matrix[0][row] + y * matrix[1][row] + z * matrix[2][row];
    }
}

void capture_pose(Registers& registers) {
    first_person_pose = {};
    if (!block_requested()) {
        return;
    }
    auto& context = *static_cast<safetyhook::Context*>(registers.native());
    sdk::actor::HeldItem item;
    Matrix matrix;
    if (!sdk::actor::read_stack(context.r14, item) || !item.name.ends_with("_sword") ||
        !memory::read(context.r15, &matrix, sizeof(matrix))) {
        return;
    }

    const float swing = std::clamp(context.xmm10.f32[0], 0.0F, 1.0F);
    const float partial_tick = std::clamp(context.xmm6.f32[0], 0.0F, 1.0F);
    float equip = 0.0F;
    const auto hand = sdk::entity::find_component(sdk::as_actor(sdk::actor::local_player()), kHandheldItemRenderState,
                                                   kHandheldStateSize);
    std::array<float, 2> equipped{};
    if (hand != 0 && memory::read(hand + kEquipProgress, equipped.data(), sizeof(equipped))) {
        equip = 1.0F - std::clamp(std::lerp(equipped[1], equipped[0], partial_tick), 0.0F, 1.0F);
    }
    if (!std::isfinite(swing) || !std::isfinite(equip)) {
        return;
    }

    // Java's item transform precedes the block transform, so the active swing also moves the guard.
    const float swing_squared = std::sin(swing * swing * std::numbers::pi_v<float>);
    const float swing_arc = std::sin(std::sqrt(swing) * std::numbers::pi_v<float>);
    translate(matrix, 0.56F, -0.52F - equip * 0.6F, -0.72F);
    rotate(matrix[2], matrix[0], (45.0F - swing_squared * 20.0F) * kRadians);
    rotate(matrix[0], matrix[1], -swing_arc * 20.0F * kRadians);
    rotate(matrix[1], matrix[2], -swing_arc * 80.0F * kRadians);
    for (std::size_t axis = 0; axis < 3; ++axis) {
        for (auto& value : matrix[axis]) value *= 0.4F;
    }
    translate(matrix, -0.5F, 0.2F, 0.0F);
    rotate(matrix[2], matrix[0], 30.0F * kRadians);
    rotate(matrix[1], matrix[2], -80.0F * kRadians);
    rotate(matrix[2], matrix[0], 60.0F * kRadians);
    first_person_pose = {context.rbp, context.r15, matrix};
}

void draw_first_person(Registers& registers) {
    const auto& context = *static_cast<safetyhook::Context*>(registers.native());
    if (first_person_pose.frame == context.rbp && first_person_pose.destination == context.r15) {
        memory::write(context.r15, &first_person_pose.matrix, sizeof(Matrix));
        first_person_pose = {};
    }
}

template <typename T>
T read(std::uintptr_t address) {
    T value{};
    return address != 0 && memory::read(address, &value, sizeof(value)) ? value : T{};
}

std::uintptr_t animation_actor(std::uintptr_t animation) {
    if (const auto actor = read<std::uintptr_t>(animation + kAnimationActor)) {
        return actor;
    }
    const auto context = read<std::uintptr_t>(animation + kAnimationContext);
    return read<std::uintptr_t>(context);
}

template <typename Visit>
void each_right_arm(std::uintptr_t animation, Visit visit) {
    const auto head = read<std::uintptr_t>(animation + kGeometryList);
    auto node = read<std::uintptr_t>(head);
    for (int walked = 0; node != 0 && node != head && walked < 32; ++walked) {
        const auto bones = read<Bones>(node + kGeometryBones);
        if (bones.begin != 0 && bones.end >= bones.begin && (bones.end - bones.begin) % kBoneStride == 0 &&
            (bones.end - bones.begin) / kBoneStride <= 1024) {
            for (auto bone = bones.begin; bone != bones.end; bone += kBoneStride) {
                if (read<std::uint64_t>(bone + kBoneName) == kRightArm) {
                    visit(bone + kBoneRotation);
                    break;
                }
            }
        }
        node = read<std::uintptr_t>(node);
    }
}

void restore_arm_pose(ThirdPersonPose& pose) {
    each_right_arm(pose.animation, [&](std::uintptr_t arm) {
        for (std::size_t index = 0; index < pose.count; ++index) {
            const auto& edit = pose.arms[index];
            if (edit.address == arm && read<ArmAngles>(arm) == edit.blocked) {
                memory::write(arm, edit.original.data(), sizeof(edit.original));
                break;
            }
        }
    });
    pose = {};
}

void hold_sword(std::uintptr_t animation, std::uintptr_t player, ThirdPersonPose& pose) {
    sdk::actor::HeldItem item;
    if (!sdk::actor::held_item(sdk::Actor::from_address(player), item) || !item.name.ends_with("_sword")) return;

    each_right_arm(animation, [&](std::uintptr_t arm) {
        if (pose.count == pose.arms.size()) return;
        ArmAngles angles{};
        if (!memory::read(arm, angles.data(), sizeof(angles)) ||
            !std::isfinite(angles[0]) || !std::isfinite(angles[1])) return;

        // The sword already contributes -18 degrees. Java's blocking arm uses -54 and -30 yaw.
        const ArmAngles blocked{angles[0] - 36.0F, angles[1] - 30.0F};
        if (memory::write(arm, blocked.data(), sizeof(blocked))) {
            pose.animation = animation;
            pose.arms[pose.count++] = {arm, angles, blocked};
        }
    });
}

void evaluate_pose(std::uintptr_t closure, std::uintptr_t arguments) {
    const auto animation = read<std::uintptr_t>(closure);
    const auto player = sdk::actor::local_player().address();
    if (third_person_player != player) {
        third_person_poses = {};
        third_person_player = player;
    }
    const bool local = player != 0 && animation != 0 && animation_actor(animation) == player;
    auto pose = third_person_poses.end();
    if (local) {
        pose = std::ranges::find(third_person_poses, animation, &ThirdPersonPose::animation);
        if (pose != third_person_poses.end()) restore_arm_pose(*pose);
    }
    animation_hook.call<void>(closure, arguments);
    // Both the player mesh and the held item build their matrices after this evaluation.
    if (local && block_requested() && !first_person::game_first_person()) {
        if (pose == third_person_poses.end()) {
            pose = std::ranges::find(third_person_poses, std::uintptr_t{0}, &ThirdPersonPose::animation);
        }
        if (pose == third_person_poses.end()) return;
        hold_sword(animation, player, *pose);
        if (pose->count != 0) {
            static std::atomic_bool logged{false};
            if (!logged.exchange(true)) platform::log::write("blockhit", "third-person sword pose evaluated");
        }
    }
}

void install() {
    if (!first_person_hook) {
        if (capture_hook.attach<capture_pose>(memory::resolve<void>(offsets::ItemInHand::FirstPersonBlockSwing)) &&
            !first_person_hook.attach<draw_first_person>(memory::resolve<void>(offsets::ItemInHand::FirstPersonPose))) {
            capture_hook.detach();
        }
    }
    if (!animation_hook) {
        animation_hook.attach(memory::resolve<void>(offsets::ActorRender::EvaluateModelPose),
                              reinterpret_cast<void*>(&evaluate_pose));
    }
}

void remove() {
    animation_hook.detach();
    first_person_hook.detach();
    capture_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}

#endif
