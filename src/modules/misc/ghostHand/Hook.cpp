#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "engine/hook/blockBreak/Progress.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "modules/Manager.hpp"
#include "modules/misc/ghostHand/GhostHand.hpp"
#include "platform/Input.hpp"

#include <cmath>
#include <cstdint>
#include <string>
#include <string_view>

namespace bigtittes::engine::hook::impl::ghost_hand {
namespace {

using client::feature::impl::misc::GhostHand;
using namespace sdk::entity::component;

constexpr float kReach = 5.0F;
constexpr float kRadians = 3.14159265F / 180.0F;

Mid build_hook;

bool container(std::string_view name) {
    static constexpr std::string_view kContainers[]{"chest", "barrel", "shulker_box", "furnace", "smoker",
                                                    "hopper", "dropper", "dispenser", "brewing_stand", "crafter"};
    for (const auto kind : kContainers) {
        if (name.find(kind) != std::string_view::npos)
            return true;
    }
    return false;
}

// the face of the cell we came from, in bedrock's order: 0 down, 1 up, 2 north (-z), 3 south, 4 west (-x), 5 east
int entered_face(int axis, int step) {
    if (axis == 1)
        return step > 0 ? 0 : 1;
    if (axis == 2)
        return step > 0 ? 2 : 3;
    return step > 0 ? 4 : 5;
}

// walks the look ray through every block, solid or not, until the first container
bool container_on_ray(sdk::Actor player, std::int32_t* found, int& face) {
    float eye[3]{};
    float feet_y = 0.0F;
    float rotation[2]{};
    if (!block_break::read_eye(player.address(), eye, &feet_y) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2))
        return false;
    const float pitch = rotation[0] * kRadians;
    const float yaw = rotation[1] * kRadians;
    const float direction[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    int cell[3];
    int step[3];
    float next[3];
    float delta[3];
    for (int axis = 0; axis < 3; ++axis) {
        cell[axis] = static_cast<int>(std::floor(eye[axis]));
        step[axis] = direction[axis] > 0.0F ? 1 : -1;
        delta[axis] = std::abs(direction[axis]) > 1.0e-6F ? 1.0F / std::abs(direction[axis]) : 1.0e9F;
        const float edge = direction[axis] > 0.0F ? cell[axis] + 1.0F - eye[axis] : eye[axis] - cell[axis];
        next[axis] = edge * delta[axis];
    }
    sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(player.address()));
    for (float travelled = 0.0F; travelled < kReach;) {
        const int axis = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
        travelled = next[axis];
        cell[axis] += step[axis];
        next[axis] += delta[axis];
        if (travelled < kReach && container(sdk::world::bare_block_name(reader.block_at(cell[0], cell[1], cell[2])))) {
            found[0] = cell[0];
            found[1] = cell[1];
            found[2] = cell[2];
            face = entered_face(axis, step[axis]);
            return true;
        }
    }
    return false;
}

// GameMode::buildBlock(game_mode, const BlockPos&, face, ...) is what a right click on a block goes through; only a
// click the player really made is moved, so Scaffold's own placements stay where they are
void on_build(Registers& registers) {
    static std::int32_t target[3]{};
    if (client::feature::Manager::instance().enabled<GhostHand>() == nullptr ||
        !platform::input::held(platform::input::Action::use) || !local_player::on_game_thread())
        return;
    const std::uintptr_t player = sdk::actor::local_player().address();
    std::int32_t clicked[3]{};
    if (player == 0 || !sdk::entity::read_bytes(registers.arg(1), clicked, sizeof(clicked)) ||
        container(sdk::world::bare_block_name(sdk::world::block_at(sdk::LocalPlayer::from_address(player), clicked[0], clicked[1], clicked[2]))))
        return;
    int face = 1;
    if (!container_on_ray(sdk::Actor::from_address(player), target, face))
        return;
    registers.set_arg(1, reinterpret_cast<std::uintptr_t>(target));
    registers.set_arg(2, static_cast<std::uintptr_t>(face));
}

void install() {
    if (!build_hook && offsets::GameMode::BuildBlock != 0) {
        if (auto* site = memory::resolve<void>(offsets::GameMode::BuildBlock))
            build_hook.attach<on_build>(site);
    }
}

void remove() {
    build_hook.detach();
}

}

const Registration registration{install, nullptr, remove};

}
