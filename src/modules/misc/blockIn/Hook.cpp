#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/blockIn/BlockIn.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "modules/misc/blockIn/Placement.hpp"
#include "engine/math/Angle.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "rendering/ui/Notification.hpp"
#include "rendering/world/View.hpp"

#include <algorithm>
#include <array>
#include <cctype>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::block_in {
namespace {

using namespace logic::block_in;
using client::feature::impl::misc::BlockIn;
using logic::scaffold::Key;
using logic::scaffold::Timer;
using sdk::actor::View;
using Clock = std::chrono::steady_clock;

constexpr auto kTick = std::chrono::milliseconds(50);
using namespace sdk::entity::component;

using sdk::actor::kEyeHeight;
using sdk::actor::kHotbarSlots;
constexpr double kRadians = logic::kDegreesPerRadian;
// how far the facing check traces, the survival block reach
constexpr double kReach = 4.5;
// the side blocks worth checking around a wall column, by the facing it sticks out to
constexpr int kFaceOffsets[6][2]{{-1, -1}, {-1, -1}, {5, 4}, {5, 4}, {2, 3}, {2, 3}};

constexpr std::string_view kPriorityNames[]{"Wool",       "Stone",     "Planks",  "Red Sandstone",
                                            "Terracotta", "End Stone", "Obsidian"};

struct State {
    bool active = false;
    std::vector<Node> nodes;
    std::optional<Target> target;
    int block_slot = -1;
    int previous_slot = -1;
    bool sneaking = false;
    bool moving = false;
    Timer click_timer;
    Timer aim_timer;
    bool aiming = false;
    float aim_yaw = 0.0F;
    float aim_pitch = 0.0F;
    bool silent = false;
    float silent_yaw = 0.0F;
    float silent_pitch = 0.0F;
    Clock::time_point ticked_at{};
    Clock::time_point turned_at{};
};

State state;

BlockIn* module() {
    return client::feature::Manager::instance().enabled<BlockIn>();
}

int player_facing(const View& player) {
    return horizontal_index(facing_from_angle(player.yaw));
}

Pos floored(double x, double y, double z) {
    return {static_cast<int>(std::floor(x)), static_cast<int>(std::floor(y)), static_cast<int>(std::floor(z))};
}

std::string title_of(const std::string& name) {
    std::string out;
    bool start = true;
    for (const char c : name) {
        if (c == '_') {
            out.push_back(' ');
            start = true;
            continue;
        }
        out.push_back(start ? static_cast<char>(std::toupper(static_cast<unsigned char>(c))) : c);
        start = false;
    }
    return out;
}

bool usable_slot(const BlockIn& block_in, std::uintptr_t actor, int slot) {
    sdk::actor::HeldItem item;
    if (!sdk::actor::hotbar_item(sdk::Actor::from_address(actor), slot, item) || item.count <= 0 || !item.block) {
        return false;
    }
    return !block_in.use_blacklist() || !sdk::actor::item_matches(item, slot + 1, block_in.blacklisted());
}

int priority_index(const sdk::actor::HeldItem& item) {
    const std::string title = title_of(item.name);
    for (std::size_t index = 0; index < std::size(kPriorityNames); ++index) {
        if (title.find(kPriorityNames[index]) != std::string::npos) {
            return static_cast<int>(index);
        }
    }
    return static_cast<int>(std::size(kPriorityNames));
}

int best_block_slot(const BlockIn& block_in, std::uintptr_t actor) {
    int best_slot = -1;
    int best_count = 0;
    float best_hardness = -1.0F;
    int best_priority = std::numeric_limits<int>::max();
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!usable_slot(block_in, actor, slot) || !sdk::actor::hotbar_item(sdk::Actor::from_address(actor), slot, item)) {
            continue;
        }
        if (block_in.priority() == BlockIn::Priority::hardest) {
            const float value = sdk::world::vanilla_hardness(item.name);
            if (!(value > best_hardness) && (value != best_hardness || item.count <= best_count)) {
                continue;
            }
            best_hardness = value;
        } else {
            const int priority = priority_index(item);
            if (priority >= best_priority && (priority != best_priority || item.count <= best_count)) {
                continue;
            }
            best_priority = priority;
        }
        best_count = item.count;
        best_slot = slot;
    }
    return best_slot;
}

int path_cost(World& world, const std::vector<Node>& path) {
    int cost = static_cast<int>(path.size());
    for (const Node& node : path) {
        for (const int facing : kHorizontals) {
            if (node.base_facing == facing || node.support_facing == facing) {
                continue;
            }
            if (node.has_support()) {
                if (!node.support_blocked(facing) && world.replaceable(node.support->offset(facing))) {
                    ++cost;
                }
                if (!world.replaceable(*node.support) && !world.bed(*node.support)) {
                    ++cost;
                }
            }
            if (!world.replaceable(node.base) && !world.bed(node.base)) {
                ++cost;
            }
            if (node.base_blocked(facing) || !world.replaceable(node.base.offset(facing))) {
                continue;
            }
            ++cost;
        }
    }
    return cost;
}

std::vector<Node> best_path(World& world, const Pos& start, int facing, const Strategy<Node>& strategy) {
    std::vector<Node> best;
    int best_cost = std::numeric_limits<int>::max();
    const int index = std::max(horizontal_index(facing), 0);
    for (int offset = 0; offset < 4; ++offset) {
        const int candidate_facing = kHorizontals[(index + offset) % 4];
        std::vector<Node> candidate = find_node_path(start, kNoFacing, facing, strategy, 0);
        if (candidate_facing == opposite(facing) || candidate.empty()) {
            continue;
        }
        const int cost = path_cost(world, candidate);
        if (!best.empty() && cost >= best_cost) {
            continue;
        }
        best_cost = cost;
        best = std::move(candidate);
    }
    // a column between two others shares its sides with them, so those sides aren't walled
    for (std::size_t index_from_end = best.size(); index_from_end >= 3; --index_from_end) {
        Node& current = best[index_from_end - 1];
        const Node& previous = best[index_from_end - 2];
        Node& preceding = best[index_from_end - 3];
        if (!current.has_support() || previous.has_support() || !preceding.has_support()) {
            continue;
        }
        if (previous.base_facing != kNoFacing) {
            current.block_base(previous.base_facing);
        }
        if (preceding.support_facing != kNoFacing) {
            preceding.block_support(preceding.support_facing);
        }
    }
    return best;
}

struct Spot {
    Pos pos;
    int facing = kDown;
};

Spot clutch_position(World& world, const View& player) {
    std::optional<Spot> best;
    double best_cost = std::numeric_limits<double>::max();
    const Pos standing = floored(player.x, player.low[1], player.z);
    std::vector<Node> candidate;
    for (int y_offset = 0; y_offset > -2; --y_offset) {
        const Pos layer{standing.x, standing.y + y_offset, standing.z};
        for (int facing_offset = 0; facing_offset < 4; ++facing_offset) {
            const int facing = kHorizontals[(player_facing(player) + facing_offset) % 4];
            const Pos adjacent = layer.offset(facing);
            if (world.air(adjacent) && world.solid(adjacent.offset(kDown))) {
                for (const int face : kFaceOffsets[facing]) {
                    if (face < 0 || !world.solid(adjacent.offset(face))) {
                        continue;
                    }
                    candidate.clear();
                    candidate.emplace_back(adjacent, facing, true);
                    const double cost = path_cost(world, candidate);
                    if (!(cost < best_cost)) {
                        continue;
                    }
                    best_cost = cost;
                    best = Spot{adjacent, face};
                }
                continue;
            }
            const double cost = path_cost(world, candidate);
            if (!world.solid(adjacent) || !(cost < best_cost)) {
                continue;
            }
            best_cost = cost;
            best = Spot{standing, facing};
        }
    }
    return best.value_or(Spot{standing, kDown});
}

std::optional<Spot> nearest_bed(World& world, const Pos& origin) {
    std::optional<Spot> nearest;
    double nearest_distance = std::numeric_limits<double>::max();
    constexpr int kRadius = 10;
    for (int x = -kRadius; x < kRadius; ++x) {
        for (int z = -kRadius; z < kRadius; ++z) {
            for (int y = -3; y < 3; ++y) {
                const Pos pos{origin.x + x, origin.y + y, origin.z + z};
                const double distance = std::sqrt(static_cast<double>(x * x + z * z));
                if (!world.bed(pos) || !(distance < nearest_distance)) {
                    continue;
                }
                const double angle = std::atan2(static_cast<double>(z), static_cast<double>(x)) * kRadians - 90.0;
                nearest_distance = distance;
                nearest = Spot{pos, facing_from_angle(angle)};
            }
        }
    }
    return nearest;
}

void build_nodes(const BlockIn& block_in, World& world, const View& player) {
    if (!state.nodes.empty() || !world.solid(floored(player.x, player.low[1] - 1.0, player.z))) {
        return;
    }
    Strategy<Node> beds;
    beds.max_depth = 4;
    beds.valid = [&](const Pos& pos) {
        return world.bed(pos);
    };
    beds.score = [&](const std::vector<Node>& path) {
        return path_cost(world, path);
    };
    const Spot clutch = clutch_position(world, player);
    const auto bed = nearest_bed(world, clutch.pos);
    if (block_in.bed_finder() && clutch.facing != kDown && bed) {
        std::vector<Node> path = best_path(world, clutch.pos, bed->facing, beds);
        std::reverse(path.begin(), path.end());
        for (Node& node : path) {
            state.nodes.push_back(std::move(node));
        }
    }
    if (state.nodes.empty()) {
        state.nodes.emplace_back(clutch.pos, kNoFacing, true);
    }
    const bool at_base = clutch.pos.y == static_cast<int>(std::floor(player.y));
    std::vector<Node> roofs;
    for (const Node& node : state.nodes) {
        if (node.has_support()) {
            roofs.emplace_back(node.support->up());
        }
    }
    state.nodes.insert(at_base ? state.nodes.end() : state.nodes.begin(), std::make_move_iterator(roofs.begin()),
                       std::make_move_iterator(roofs.end()));
}

// the walls (and roof) a column still needs, each as a path of clicks that ends with the wall block
void compute_paths(World& world, const Pos& enclosure, Node& node, const View& player) {
    if (!node.paths.empty()) {
        return;
    }
    int starting = player_facing(player);
    if (node.base_facing != kNoFacing && horizontal_index(node.base_facing) != -1) {
        starting = horizontal_index(opposite(node.base_facing));
    }
    PosSet occupied;
    PosSet enclosure_blocks;
    for (auto existing = state.nodes.rbegin(); existing != state.nodes.rend(); ++existing) {
        if (existing->has_support()) {
            enclosure_blocks.insert(existing->base);
            enclosure_blocks.insert(*existing->support);
        }
        for (const Segment& segment : existing->paths) {
            for (const Target& target : segment.pending) {
                occupied.insert(target.placed());
            }
        }
    }
    Strategy<Target> strategy;
    strategy.max_depth = 2;
    strategy.valid = [&](const Pos& pos) {
        return occupied.contains(pos) || (!world.empty(pos) && world.solid(pos) && !world.interactive(pos));
    };
    strategy.can_visit = [&](const Pos& pos) {
        return !enclosure_blocks.contains(pos) && !node.occupied.contains(pos) && world.space_clear(pos);
    };
    const Vec eye{enclosure.x + 0.5, world.eye_y(), enclosure.z + 0.5};
    const bool vertical = !node.has_support() && node.base.y > player.y;
    if (vertical) {
        if (world.replaceable(node.base)) {
            std::vector<Target> path = find_placement_path(world, enclosure, eye, node.base, kUp, kDown, strategy, 0);
            if (!path.empty()) {
                node.paths.push_back({kUp, {path.begin(), path.end()}});
            }
        }
        return;
    }
    for (int offset = 0; offset < 4; ++offset) {
        const int facing = kHorizontals[(starting + offset) % 4];
        if (facing == node.support_facing || facing == node.base_facing) {
            continue;
        }
        const Pos adjacent_base = node.base.offset(facing);
        const bool base_blocked =
            occupied.contains(adjacent_base) || node.base_blocked(facing) || world.solid(adjacent_base);
        bool upper_blocked = true;
        if (node.has_support()) {
            const Pos adjacent_upper = node.support->offset(facing);
            upper_blocked =
                occupied.contains(adjacent_upper) || node.support_blocked(facing) || world.solid(adjacent_upper);
        }
        if (base_blocked && upper_blocked) {
            continue;
        }
        const Pos primary = base_blocked ? *node.support : node.base;
        std::vector<Target> path =
            find_placement_path(world, enclosure, eye, primary.offset(facing), facing, facing, strategy, 0);
        if (path.empty()) {
            if (base_blocked) {
                continue;
            }
            if (!upper_blocked) {
                path = find_placement_path(world, enclosure, eye, node.support->offset(facing), facing, facing,
                                           strategy, 0);
                if (path.empty()) {
                    continue;
                }
            }
        } else if (!base_blocked && !upper_blocked) {
            Target upper{adjacent_base, kUp, true, static_cast<int>(path.size())};
            path.push_back(upper);
        }
        if (path.empty()) {
            continue;
        }
        node.paths.push_back({facing, {path.begin(), path.end()}});
    }
    const int facing_index = player_facing(player);
    std::stable_sort(node.paths.begin(), node.paths.end(), [facing_index](const Segment& first, const Segment& second) {
        return std::abs(facing_index - first.facing) > std::abs(facing_index - second.facing);
    });
}

void stop_rotating(bool release_silent) {
    state.aiming = false;
    if (release_silent) {
        state.silent = false;
    }
}

// whether the look ray already lands where the target wants to be clicked
bool facing_target(World& world, const View& player) {
    if (!state.target) {
        return false;
    }
    Pos pos;
    int face = kNoFacing;
    Vec point;
    if (state.silent) {
        const double yaw = state.silent_yaw / kRadians;
        const double pitch = state.silent_pitch / kRadians;
        const Vec eye = world.eye();
        const Vec end{eye.x - std::sin(yaw) * std::cos(pitch) * kReach, eye.y - std::sin(pitch) * kReach,
                      eye.z + std::cos(yaw) * std::cos(pitch) * kReach};
        const Hit hit = world.raycast(eye, end);
        if (!hit.block) {
            return false;
        }
        pos = hit.pos;
        face = hit.face;
        point = hit.point;
    } else {
        logic::scaffold::Hit hit;
        if (!logic::scaffold::game_hit(player.actor.address(), hit) || !hit.block) {
            return false;
        }
        pos = {hit.x, hit.y, hit.z};
        face = hit.face;
        point = {hit.point[0], hit.point[1], hit.point[2]};
    }
    if (!(pos == state.target->support)) {
        return false;
    }
    const int required = state.target->offset_from_support ? state.target->facing : kNoFacing;
    const Vec& wanted = state.target->hit_point;
    const double distance =
        std::sqrt((wanted.x - point.x) * (wanted.x - point.x) + (wanted.y - point.y) * (wanted.y - point.y) +
                  (wanted.z - point.z) * (wanted.z - point.z));
    return required == kNoFacing || (required == face && distance <= 0.3);
}

void clear_movement() {
    if (state.moving) {
        logic::scaffold::cancel_task();
        state.moving = false;
    }
}

// puts everything back the way it was and switches the module off
void finish(sdk::Actor actor, BlockIn* block_in, bool keep_sneak) {
    if (state.previous_slot != -1 && block_in != nullptr && block_in->return_to_last_slot() && actor &&
        state.previous_slot != sdk::actor::selected_slot(actor)) {
        logic::scaffold::select_slot(actor.address(), state.previous_slot);
    }
    View player;
    const bool readable = actor && sdk::actor::read_view(actor, player);
    clear_movement();
    if (readable) {
        logic::scaffold::tick_task(player);
    }
    // a kept sneak stays down in the game until the sneak key is pressed again
    if (state.sneaking && !keep_sneak) {
        logic::scaffold::press(Key::sneak, false);
    }
    if (readable) {
        logic::scaffold::apply_input(sdk::actor::move_input_state(actor));
    }
    logic::scaffold::restore_physical_input();
    state = State{};
    if (block_in != nullptr && block_in->is_enabled()) {
        block_in->set_enabled(false);
    }
}

void notify(std::string text) {
    rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "Block-In Disabled", std::move(text),
                                      2.0F);
}

std::vector<Box> other_entities(std::uintptr_t actor) {
    std::vector<Box> boxes;
    std::uint32_t self = 0;
    if (!sdk::entity::read_bytes(actor + kContextIdentifier, &self, sizeof(self))) {
        return boxes;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(actor, targets);
    for (std::size_t index = 0; index < count; ++index) {
        if (targets[index].identifier == self) {
            continue;
        }
        boxes.push_back({{targets[index].low[0], targets[index].low[1], targets[index].low[2]},
                         {targets[index].high[0], targets[index].high[1], targets[index].high[2]}});
    }
    return boxes;
}

// picks the first click still possible, walking the columns from the last; false when a path broke on the way
void select_target(World& world, const Pos& enclosure, const View& player, int& failed) {
    const Vec eye = world.eye();
    for (int index = static_cast<int>(state.nodes.size()) - 1; index >= 0; --index) {
        Node& node = state.nodes[static_cast<std::size_t>(index)];
        if (node.paths.empty() || state.target) {
            continue;
        }
        int invalid = 0;
        const auto broke = [&]() {
            if (node.retry == 0) {
                ++invalid;
            } else {
                ++failed;
            }
            node.paths.erase(node.paths.begin());
        };
        while (!node.paths.empty()) {
            std::deque<Target>& pending = node.paths.front().pending;
            while (!pending.empty()) {
                const Target& candidate = pending.front();
                const Pos placed = candidate.placed();
                if (!world.replaceable(placed)) {
                    pending.pop_front();
                    continue;
                }
                if (!world.space_clear(placed)) {
                    broke();
                    break;
                }
                const auto hit = first_hit_point(world, eye, candidate);
                if (!hit) {
                    broke();
                    break;
                }
                const Box bounds{
                    {node.base.x - 1.0, node.base.y - 1.0, node.base.z - 1.0},
                    {node.base.x + 2.0, node.base.y + (node.has_support() ? 2.0 : 1.0) + 1.0, node.base.z + 2.0}};
                if (world.entity_path_clear(bounds, eye, *hit)) {
                    state.target = candidate;
                    state.target->hit_point = *hit;
                    break;
                }
                broke();
                break;
            }
            if (state.target) {
                break;
            }
            // a path that broke on a retry doesn't stop the next one being dropped below, same as the original
            if (node.paths.empty() || invalid != 0) {
                continue;
            }
            // every click on this path is done
            node.paths.erase(node.paths.begin());
            node.retry = -1;
        }
        if (invalid <= 0 || state.target || !node.paths.empty() || node.retry != 0) {
            continue;
        }
        compute_paths(world, enclosure, node, player);
        ++node.retry;
        ++index;
    }
}

// sneaking drops the camera (the look ray starts there) while the player's position stays at the standing eye, so the
// camera is used whenever it sits on the player (first person); aiming from 1.62 while crouched misses the face
double eye_height(const View& player) {
    float camera[3]{};
    if (rendering::world::ahead(0.0F, camera) && std::hypot(camera[0] - player.x, camera[2] - player.z) < 0.5) {
        const double height = camera[1] - player.low[1];
        if (height > 0.5 && height < 2.0) {
            return height;
        }
    }
    float position[3]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(player.actor, kStateVector, kStateVectorSize), position,
                                  3)) {
        return kEyeHeight;
    }
    const double height = position[1] - player.low[1];
    return height > 0.5 && height < 2.0 ? height : kEyeHeight;
}

void tick(BlockIn& block_in, const View& player) {
    World world(player.actor.address(), {player.x, player.y, player.z},
                {{player.low[0], player.low[1], player.low[2]}, {player.high[0], player.high[1], player.high[2]}},
                eye_height(player), other_entities(player.actor.address()));
    logic::scaffold::tick_task(player);
    if (state.block_slot == -1 || !usable_slot(block_in, player.actor.address(), state.block_slot)) {
        state.block_slot = best_block_slot(block_in, player.actor.address());
    }
    if (state.block_slot != -1 && state.nodes.empty()) {
        build_nodes(block_in, world, player);
    }
    if (state.block_slot == -1 || state.nodes.empty()) {
        notify(state.block_slot == -1 ? (state.nodes.empty() ? "No blocks in hotbar!" : "Ran out of blocks!")
                                      : "Could not block in!");
        finish(player.actor, &block_in, block_in.keep_sneak());
        return;
    }
    const Pos enclosure = state.nodes.front().base;
    if (!world.space_clear(enclosure)) {
        notify("Entity in the way!");
        finish(player.actor, &block_in, block_in.keep_sneak());
        return;
    }
    logic::scaffold::select_slot(player.actor.address(), state.block_slot);
    const bool standing = world.inside_column(enclosure);
    if (!standing) {
        const double target_x = enclosure.x + 0.5;
        const double target_z = enclosure.z + 0.5;
        if (std::hypot(player.x - target_x, player.z - target_z) > 1.75) {
            finish(player.actor, &block_in, block_in.keep_sneak());
            return;
        }
        if (!state.moving) {
            logic::scaffold::submit_task(target_x, target_z, false, false, 0.075);
            state.moving = true;
        }
    } else {
        if (block_in.sneak() && !state.sneaking) {
            state.sneaking = true;
        }
        clear_movement();
    }
    if (state.sneaking) {
        logic::scaffold::press(Key::sneak, true);
    }
    int without_paths = 0;
    for (auto node = state.nodes.rbegin(); node != state.nodes.rend(); ++node) {
        if (!node->paths.empty() || node->retry != 0) {
            continue;
        }
        compute_paths(world, enclosure, *node, player);
        if (node->paths.empty() && node->has_support()) {
            ++without_paths;
        }
    }
    state.target.reset();
    int failed = 0;
    select_target(world, enclosure, player, failed);
    if (!state.target) {
        if (failed > 0) {
            notify("Failed to place " + std::to_string(failed) + " block(s)!");
        } else if (without_paths > 0) {
            notify("No valid path found!");
        }
        finish(player.actor, &block_in, block_in.keep_sneak());
        return;
    }
    const Pos placed = state.target->placed();
    const bool can_place = (standing || !world.inside_column(placed)) && facing_target(world, player);
    if (!can_place) {
        if (!state.aiming && block_in.silent_aim() && !state.silent) {
            state.silent = true;
            state.silent_yaw = player.yaw;
            state.silent_pitch = player.pitch;
        }
        // half the place delay passes before the next block is aimed at
        if (state.aim_timer.passed(block_in.place_delay() / 2.0)) {
            const Vec eye = world.eye();
            const Vec& point = state.target->hit_point;
            const double dx = point.x - eye.x;
            const double dz = point.z - eye.z;
            state.aim_yaw = static_cast<float>(std::atan2(-dx, dz) * kRadians);
            state.aim_pitch = static_cast<float>(-std::atan2(point.y - eye.y, std::hypot(dx, dz)) * kRadians);
            state.aiming = true;
        } else {
            stop_rotating(false);
        }
        return;
    }
    stop_rotating(false);
    if (state.click_timer.passed(block_in.place_delay())) {
        // a click the game turned down is tried again next tick instead of waiting out the delay
        if (logic::scaffold::build_block(player.actor.address(), state.target->support.x, state.target->support.y,
                                         state.target->support.z,
                                         state.target->facing == kNoFacing ? kUp : state.target->facing)) {
            state.click_timer.reset();
            state.aim_timer.reset();
        }
    }
}

// turns at most `speed` degrees a tick, easing out over the last stretch
float step_towards(float difference, float speed, float elapsed) {
    const float limit = speed * elapsed / 0.05F;
    const float eased = limit * std::clamp(std::abs(difference) / std::max(speed * 2.0F, 1.0F), 0.25F, 1.0F);
    return std::clamp(difference, -eased, eased);
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto actor = local_player_ref.address();
    BlockIn* block_in = module();
    if (block_in == nullptr || actor == 0) {
        if (state.active) {
            auto* any = client::feature::Manager::instance().find<BlockIn>();
            finish(player_actor, any, any != nullptr && any->keep_sneak());
        }
        return;
    }
    View player;
    if (!sdk::actor::read_view(player_actor, player)) {
        return;
    }
    if (!state.active) {
        state = State{};
        state.active = true;
        state.previous_slot = sdk::actor::selected_slot(player_actor);
    }
    const auto now = Clock::now();
    const float elapsed = state.turned_at == Clock::time_point{}
        ? 0.0F
        : std::min(std::chrono::duration<float>(now - state.turned_at).count(), 0.1F);
    state.turned_at = now;
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        tick(*block_in, player);
        if (!state.active) {
            return;
        }
    }
    if (state.aiming) {
        const float speed = static_cast<float>(block_in->aim_speed()) * 1.5F;
        if (state.silent) {
            state.silent_yaw += step_towards(logic::wrap_degrees(state.aim_yaw - state.silent_yaw), speed, elapsed);
            state.silent_pitch += step_towards(state.aim_pitch - state.silent_pitch, speed, elapsed);
        } else if (delta != nullptr) {
            delta[1] += step_towards(logic::wrap_degrees(state.aim_yaw - player.yaw), speed, elapsed);
            delta[0] -= step_towards(state.aim_pitch - player.pitch, speed, elapsed);
        }
    }
    logic::scaffold::apply_input(sdk::actor::move_input_state(player_actor));
}

// silent aim only turns the rotation the server is told about
void on_write(std::uintptr_t packet) {
    if (!local_player::on_game_thread() || !state.active || !state.silent || module() == nullptr) {
        return;
    }
    const float rotation[2]{state.silent_pitch, state.silent_yaw};
    sdk::entity::write_bytes(packet + auth_input::rotation, rotation, sizeof(rotation));
    sdk::entity::write_bytes(packet + auth_input::head_yaw, &state.silent_yaw, sizeof(state.silent_yaw));
}

void install() {
    local_player::listen_turn(&on_turn);
    auth_input::listen_write(&on_write);
}

void remove() {
    if (state.active) {
        state = State{};
        logic::scaffold::restore_physical_input();
    }
}

}

const Registration registration{install, nullptr, remove};

}
