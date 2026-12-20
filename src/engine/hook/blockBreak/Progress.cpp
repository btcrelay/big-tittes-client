#include "engine/hook/blockBreak/Progress.hpp"

#include "engine/hook/Backend.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/math/Angle.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <random>

namespace bigtittes::engine::hook::impl::block_break {
namespace {

using namespace sdk::entity::component;
constexpr std::uintptr_t kHitType = layout::Hit::HitType;
constexpr std::uintptr_t kHitFace = layout::Hit::HitFace;
constexpr std::uintptr_t kHitBlock = layout::Hit::HitBlock;
constexpr std::uintptr_t kHitPoint = layout::Hit::HitPoint;
constexpr std::size_t kHitResultSize = layout::Hit::HitResultSize;
constexpr std::uintptr_t kPlayerGameMode = layout::GameMode::PlayerGameMode;
constexpr std::uintptr_t kDestroyProgress = layout::GameMode::DestroyProgress;
// HitResultType: 0 is a block, 1 an entity, 2 and 3 nothing in reach
constexpr std::int32_t kBlockHit = 0;
constexpr int kFaceUp = 1;
constexpr double kReach = 4.5;
constexpr double kRadians = logic::kDegreesPerRadian;
constexpr std::size_t kOwners = 3;

struct Rotation {
    Block block;
    bool silent = true;
};

struct Slot {
    std::optional<Target> claim;
    std::optional<Rotation> rotation;
    bool holding = false;
};

Detour handler_hook;
Mid start_hook;
Mid continue_hook;
std::mutex mutex;
std::array<Slot, kOwners> slots;
bool attack_sent = false;
std::mt19937 random_engine{std::random_device{}()};

std::optional<Target> active_claim() {
    std::lock_guard lock(mutex);
    for (const Slot& slot : slots) {
        if (slot.claim) {
            return slot.claim;
        }
    }
    return std::nullopt;
}

std::optional<Rotation> active_rotation() {
    std::lock_guard lock(mutex);
    for (const Slot& slot : slots) {
        if (slot.rotation) {
            return slot.rotation;
        }
    }
    return std::nullopt;
}

void sync_attack() {
    bool wanted = false;
    {
        std::lock_guard lock(mutex);
        for (const Slot& slot : slots) {
            wanted = wanted || slot.holding;
        }
    }
    if (wanted != attack_sent) {
        platform::input::send(platform::input::Action::attack, wanted);
        attack_sent = wanted;
    }
}

bool angles_to(std::uintptr_t player, const Block& block, float& yaw, float& pitch) {
    float eye[3]{};
    float feet_y = 0.0F;
    if (!read_eye(player, eye, &feet_y)) {
        return false;
    }
    const double dx = block.x + 0.5 - eye[0];
    const double dy = block.y + 0.5 - eye[1];
    const double dz = block.z + 0.5 - eye[2];
    yaw = static_cast<float>(std::atan2(-dx, dz) * kRadians);
    pitch = static_cast<float>(-std::atan2(dy, std::hypot(dx, dz)) * kRadians);
    return true;
}

// not silent: the camera itself turns onto the block, every frame
void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player = local_player_ref.address();
    const auto rotation = active_rotation();
    float yaw = 0.0F;
    float pitch = 0.0F;
    float current[2]{};
    if (!rotation || rotation->silent || delta == nullptr || !local_player_ref ||
        !angles_to(player, rotation->block, yaw, pitch) ||
        !sdk::entity::read_floats(sdk::entity::find_component(sdk::as_actor(local_player_ref), kActorRotation, kActorRotationSize), current,
                                  2)) {
        return;
    }
    // the turn delta runs opposite to pitch
    delta[1] += static_cast<float>(std::remainder(yaw - current[1], 360.0F));
    delta[0] -= pitch - current[0];
}

// silent: only the head the server is told about turns
void on_write(std::uintptr_t packet) {
    if (!local_player::on_game_thread()) {
        return;
    }
    const auto rotation = active_rotation();
    const std::uintptr_t player = sdk::actor::local_player().address();
    float yaw = 0.0F;
    float pitch = 0.0F;
    if (!rotation || !rotation->silent || player == 0 || !angles_to(player, rotation->block, yaw, pitch)) {
        return;
    }
    const float written[2]{pitch, yaw};
    sdk::entity::write_bytes(packet + auth_input::rotation, written, sizeof(written));
    sdk::entity::write_bytes(packet + auth_input::head_yaw, &yaw, sizeof(yaw));
}

// the destroy/attack handler gets a copy of the frame's hit result pointing at the claimed block instead
std::uintptr_t on_handle(std::uintptr_t client, std::uintptr_t input, std::uintptr_t hit, std::uintptr_t liquid) {
    const auto active = active_claim();
    if (!active || hit == 0) {
        return handler_hook.call<std::uintptr_t>(client, input, hit, liquid);
    }
    alignas(16) static std::uint8_t fake[kHitResultSize]{};
    if (!sdk::entity::read_bytes(hit, fake, sizeof(fake))) {
        return handler_hook.call<std::uintptr_t>(client, input, hit, liquid);
    }
    const std::int32_t type = kBlockHit;
    const std::int32_t face = active->face;
    const std::int32_t block[3]{active->block.x, active->block.y, active->block.z};
    std::memcpy(fake + kHitType, &type, sizeof(type));
    std::memcpy(fake + kHitFace, &face, sizeof(face));
    std::memcpy(fake + kHitBlock, block, sizeof(block));
    std::memcpy(fake + kHitPoint, active->point, sizeof(active->point));
    return handler_hook.call<std::uintptr_t>(client, input, reinterpret_cast<std::uintptr_t>(fake), liquid);
}

// starting and continuing to break go after the claimed block too; continuing on any other block would restart it
void retarget(Registers& registers) {
    static std::int32_t block[3]{};
    const auto active = active_claim();
    if (!active) {
        return;
    }
    block[0] = active->block.x;
    block[1] = active->block.y;
    block[2] = active->block.z;
    registers.set_arg(1, reinterpret_cast<std::uintptr_t>(block));
    registers.set_arg(2, static_cast<std::uintptr_t>(active->face));
}

void install() {
    if (!handler_hook) {
        handler_hook.attach(memory::resolve<void>(offsets::BlockPick::HandleDestroyOrAttack),
                            reinterpret_cast<void*>(&on_handle));
    }
    if (!start_hook) {
        start_hook.attach<retarget>(memory::resolve<void>(offsets::GameMode::StartDestroyBlock));
    }
    if (!continue_hook) {
        continue_hook.attach<retarget>(memory::resolve<void>(offsets::GameMode::ContinueDestroyBlock));
    }
    local_player::listen_turn(&on_turn);
    auth_input::listen_write(&on_write);
}

void remove() {
    handler_hook.detach();
    start_hook.detach();
    continue_hook.detach();
    {
        std::lock_guard lock(mutex);
        slots = {};
    }
    sync_attack();
}

}

void claim(Owner owner, const std::optional<Target>& target) {
    std::lock_guard lock(mutex);
    slots[static_cast<std::size_t>(owner)].claim = target;
}

void rotate(Owner owner, const std::optional<Block>& block, bool silent) {
    std::lock_guard lock(mutex);
    slots[static_cast<std::size_t>(owner)].rotation =
        block ? std::optional<Rotation>(Rotation{*block, silent}) : std::nullopt;
}

void hold_attack(Owner owner, bool held) {
    {
        std::lock_guard lock(mutex);
        slots[static_cast<std::size_t>(owner)].holding = held;
    }
    sync_attack();
}

void release(Owner owner) {
    {
        std::lock_guard lock(mutex);
        slots[static_cast<std::size_t>(owner)] = {};
    }
    sync_attack();
}

bool read_eye(std::uintptr_t player, float* eye, float* feet_y) {
    const auto player_ref = sdk::Actor::from_address(player);
    float box[6]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_ref, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_ref, kShape, kShapeSize), box, 6)) {
        return false;
    }
    *feet_y = box[1];
    return true;
}

std::optional<Target> aim_at(std::uintptr_t player, const Block& block, std::array<float, 3>* point) {
    float eye[3]{};
    float feet_y = 0.0F;
    if (!read_eye(player, eye, &feet_y)) {
        return std::nullopt;
    }
    float from[3]{eye[0], eye[1], eye[2]};
    int face = -1;
    if (feet_y > static_cast<float>(block.y)) {
        face = kFaceUp;
    } else {
        std::uniform_real_distribution<float> jitter(-0.2F, 0.2F);
        from[1] = static_cast<float>(block.y) + 0.5F + jitter(random_engine);
    }
    Target made{block, face};
    const float low[3]{static_cast<float>(block.x), static_cast<float>(block.y), static_cast<float>(block.z)};
    for (int axis = 0; axis < 3; ++axis) {
        made.point[axis] = std::clamp(from[axis], low[axis], low[axis] + 1.0F);
    }
    if (face == -1) {
        // the side whose neighbour's middle sits closest to the point
        constexpr int kSides[4][3]{{0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
        double best = 10.0;
        for (int side = 0; side < 4; ++side) {
            const double dx = block.x + kSides[side][0] + 0.5 - made.point[0];
            const double dz = block.z + kSides[side][2] + 0.5 - made.point[2];
            if (const double manhattan = std::abs(dx) + std::abs(dz); manhattan < best) {
                best = manhattan;
                face = side + 2;
            }
        }
    }
    if (point != nullptr) {
        *point = {made.point[0], made.point[1], made.point[2]};
    }
    const double dx = made.point[0] - eye[0];
    const double dy = made.point[1] - eye[1];
    const double dz = made.point[2] - eye[2];
    if (std::sqrt(dx * dx + dy * dy + dz * dz) >= kReach) {
        return std::nullopt;
    }
    return made;
}

float destroy_progress(std::uintptr_t player) {
    std::uintptr_t game_mode = 0;
    float progress = 0.0F;
    if (!sdk::entity::read_bytes(player + kPlayerGameMode, &game_mode, sizeof(game_mode)) || game_mode == 0 ||
        !sdk::entity::read_floats(game_mode + kDestroyProgress, &progress, 1) || !std::isfinite(progress)) {
        return 0.0F;
    }
    return progress;
}

void set_destroy_progress(std::uintptr_t player, float progress) {
    std::uintptr_t game_mode = 0;
    if (sdk::entity::read_bytes(player + kPlayerGameMode, &game_mode, sizeof(game_mode)) && game_mode != 0)
        sdk::entity::write_bytes(game_mode + kDestroyProgress, &progress, sizeof(progress));
}

const Registration registration{install, nullptr, remove};

}
