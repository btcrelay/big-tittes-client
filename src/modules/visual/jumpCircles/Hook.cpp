#include "modules/Manager.hpp"
#include "modules/visual/jumpCircles/JumpCircles.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "modules/visual/jumpCircles/Sonar.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/actor/Status.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <memory>
#include <unordered_map>
#include <vector>

namespace bigtittes::engine::hook::impl::jump_circles {
namespace {

using client::feature::impl::visual::JumpCircles;
using Surface = JumpCircles::Surface;
using Point = JumpCircles::Point;
using Clock = std::chrono::steady_clock;
constexpr auto kState = sdk::entity::component::kStateVector;
using sdk::entity::component::kOnGround;
using sdk::entity::component::kShape;
constexpr auto kDead = sdk::entity::type_hash("IsDeadFlagComponent");

logic::jump_circles::Trigger trigger;
std::uintptr_t last_world = 0;

struct Shape {
    bool solid = false;
    std::array<float, 6> box{};
};

std::shared_ptr<const std::vector<Surface>> terrain(std::uintptr_t player, const Point& center, float radius) {
    const int reach = static_cast<int>(std::ceil(radius + 1.0F));
    const int side = reach * 2 + 1;
    const int origin[3]{static_cast<int>(std::floor(center[0])) - reach,
                        static_cast<int>(std::floor(center[1])) - reach,
                        static_cast<int>(std::floor(center[2])) - reach};
    const auto index = [side](int x, int y, int z) {
        return static_cast<std::size_t>((y * side + z) * side + x);
    };
    std::vector<Shape> cells(static_cast<std::size_t>(side) * side * side);
    std::unordered_map<std::uintptr_t, Shape> shapes;
    const sdk::world::BlockReader reader(sdk::LocalPlayer::from_address(player));
    for (int y = 0; y < side; ++y) {
        if (origin[1] + y < -512 || origin[1] + y >= 1024)
            continue;
        for (int z = 0; z < side; ++z)
            for (int x = 0; x < side; ++x) {
                const auto block = reader.block_at(origin[0] + x, origin[1] + y, origin[2] + z);
                if (block == 0)
                    continue;
                auto [found, inserted] = shapes.try_emplace(block);
                if (inserted) {
                    auto& shape = found->second;
                    shape.solid = sdk::world::is_solid(sdk::world::block_name(block)) &&
                        sdk::world::visual_shape(block, shape.box.data());
                    for (int axis = 0; axis < 3; ++axis) {
                        shape.solid &= std::isfinite(shape.box[axis]) && std::isfinite(shape.box[axis + 3]) &&
                            shape.box[axis + 3] > shape.box[axis];
                        shape.box[axis] = std::clamp(shape.box[axis], 0.0F, 1.0F);
                        shape.box[axis + 3] = std::clamp(shape.box[axis + 3], 0.0F, 1.0F);
                    }
                }
                cells[index(x, y, z)] = found->second;
            }
    }
    auto surfaces = std::make_shared<std::vector<Surface>>();
    for (int y = 1; y + 1 < side; ++y)
        for (int z = 1; z + 1 < side; ++z)
            for (int x = 1; x + 1 < side; ++x) {
                const auto& shape = cells[index(x, y, z)];
                if (!shape.solid)
                    continue;
                const int cell[3]{x, y, z};
                for (int axis = 0; axis < 3; ++axis)
                    for (const int normal : {-1, 1}) {
                        // Keep undersides for occlusion; the wave itself only uses tops and sides.
                        const float face = shape.box[axis + (normal > 0 ? 3 : 0)];
                        int next[3]{x, y, z};
                        next[axis] += normal;
                        const auto& neighbor = cells[index(next[0], next[1], next[2])];
                        const int u = (axis + 1) % 3, v = (axis + 2) % 3;
                        const bool boundary = std::abs(face - (normal > 0 ? 1.0F : 0.0F)) < 0.0001F;
                        const bool covered = neighbor.solid && boundary &&
                            std::abs(neighbor.box[axis + (normal > 0 ? 0 : 3)] - (normal > 0 ? 0.0F : 1.0F)) <
                                0.0001F &&
                            neighbor.box[u] <= shape.box[u] && neighbor.box[u + 3] >= shape.box[u + 3] &&
                            neighbor.box[v] <= shape.box[v] && neighbor.box[v + 3] >= shape.box[v + 3];
                        if (covered)
                            continue;
                        Surface surface;
                        surface.axis = axis;
                        surface.normal = normal;
                        surface.plane = origin[axis] + cell[axis] + face;
                        surface.low[0] = origin[u] + cell[u] + shape.box[u];
                        surface.high[0] = origin[u] + cell[u] + shape.box[u + 3];
                        surface.low[1] = origin[v] + cell[v] + shape.box[v];
                        surface.high[1] = origin[v] + cell[v] + shape.box[v + 3];
                        surfaces->push_back(surface);
                    }
            }
    return surfaces;
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    auto* module = client::feature::Manager::instance().find<JumpCircles>();
    if (module == nullptr || !module->is_enabled() || player == 0) {
        trigger.reset();
        last_world = 0;
        return;
    }
    if (!sdk::actor::in_world() || sdk::entity::has_component(player_actor, kDead)) {
        module->set_world(0);
        trigger.reset();
        last_world = 0;
        return;
    }
    std::uintptr_t level = 0;
    if (!sdk::entity::read_bytes(player + layout::Hit::PlayerLevel, &level, sizeof(level)) || level == 0) {
        trigger.reset();
        return;
    }
    // BlockSource wrappers/camera availability are not world identities.
    const auto world = level ^ player;
    if (last_world != world)
        trigger.reset();
    last_world = world;
    module->set_world(world);
    float state[9]{}, box[8]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player_actor, kState, 36), state, 9) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player_actor, kShape, 32), box, 8))
        return;
    Point feet{(box[0] + box[3]) * 0.5F, box[1], (box[2] + box[5]) * 0.5F};
    if (!std::isfinite(feet[0]) || !std::isfinite(feet[1]) || !std::isfinite(feet[2]) || !std::isfinite(state[7]))
        return;
    const double seconds = std::chrono::duration<double>(Clock::now().time_since_epoch()).count();
    Point center;
    if (trigger.update(sdk::entity::has_component(player_actor, kOnGround), feet, state[7], seconds, center)) {
        module->spawn(center, terrain(player, center, module->radius()));
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}
}
const Registration registration{install};
}
