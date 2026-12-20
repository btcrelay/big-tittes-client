#include "modules/misc/blockIn/Placement.hpp"

#include "engine/sdk/world/Block.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>
#include <string_view>
#include <utility>

namespace bigtittes::engine::logic::block_in {
namespace {

constexpr int kOffsets[6][3]{{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};
// entities are hit a little outside their box, like the game's collision border
constexpr double kCollisionBorder = 0.1;
constexpr double kContract = 0.002;

constexpr std::string_view kReplaceable[]{"water",      "lava",     "fire",         "tallgrass",      "short_grass",
                                          "tall_grass", "fern",     "deadbush",     "dead_bush",      "vine",
                                          "snow_layer", "seagrass", "double_plant", "structure_void", "light_block"};
constexpr std::string_view kInteractive[]{"anvil",          "barrier",       "beacon",     "bed",
                                          "brewing_stand",  "button",        "cake",       "chest",
                                          "crafting_table", "command_block", "dragon_egg", "daylight_detector",
                                          "door",           "dispenser",     "dropper",    "enchanting_table",
                                          "fence_gate",     "furnace",       "hopper",     "jukebox",
                                          "lever",          "noteblock",     "sign",       "comparator",
                                          "repeater",       "trapdoor"};

std::string_view bare(std::string_view name) {
    if (const auto colon = name.rfind(':'); colon != std::string_view::npos) {
        name.remove_prefix(colon + 1);
    }
    if (name.starts_with("tile.")) {
        name.remove_prefix(5);
    }
    return name;
}

Box cube(const Pos& pos, double shrink) {
    return {{pos.x + shrink, pos.y + shrink, pos.z + shrink},
            {pos.x + 1.0 - shrink, pos.y + 1.0 - shrink, pos.z + 1.0 - shrink}};
}

Box grow(const Box& box, double amount) {
    return {{box.low[0] - amount, box.low[1] - amount, box.low[2] - amount},
            {box.high[0] + amount, box.high[1] + amount, box.high[2] + amount}};
}

bool overlaps(const Box& a, const Box& b) {
    for (int axis = 0; axis < 3; ++axis) {
        if (a.high[axis] <= b.low[axis] || a.low[axis] >= b.high[axis]) {
            return false;
        }
    }
    return true;
}

bool contains(const Box& box, const Vec& point) {
    const double values[3]{point.x, point.y, point.z};
    for (int axis = 0; axis < 3; ++axis) {
        if (values[axis] <= box.low[axis] || values[axis] >= box.high[axis]) {
            return false;
        }
    }
    return true;
}

bool segment_hits(const Box& box, const Vec& from, const Vec& to) {
    const double start[3]{from.x, from.y, from.z};
    const double delta[3]{to.x - from.x, to.y - from.y, to.z - from.z};
    double enter = 0.0;
    double leave = 1.0;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(delta[axis]) < 1.0e-9) {
            if (start[axis] < box.low[axis] || start[axis] > box.high[axis]) {
                return false;
            }
            continue;
        }
        double near = (box.low[axis] - start[axis]) / delta[axis];
        double far = (box.high[axis] - start[axis]) / delta[axis];
        if (near > far) {
            std::swap(near, far);
        }
        enter = std::max(enter, near);
        leave = std::min(leave, far);
        if (enter > leave) {
            return false;
        }
    }
    return true;
}

Vec closest_point(const Box& box, const Vec& point) {
    return {std::clamp(point.x, box.low[0], box.high[0]), std::clamp(point.y, box.low[1], box.high[1]),
            std::clamp(point.z, box.low[2], box.high[2])};
}

std::array<Vec, 4> face_corners(int facing, double min_x, double min_y, double min_z, double max_x, double max_y,
                                double max_z) {
    switch (facing) {
    case 0:
        return {{{min_x, min_y, min_z}, {min_x, min_y, max_z}, {max_x, min_y, max_z}, {max_x, min_y, min_z}}};
    case 1:
        return {{{min_x, max_y, min_z}, {max_x, max_y, min_z}, {max_x, max_y, max_z}, {min_x, max_y, max_z}}};
    case 2:
        return {{{min_x, min_y, min_z}, {max_x, min_y, min_z}, {max_x, max_y, min_z}, {min_x, max_y, min_z}}};
    case 3:
        return {{{min_x, min_y, max_z}, {max_x, min_y, max_z}, {max_x, max_y, max_z}, {min_x, max_y, max_z}}};
    case 4:
        return {{{min_x, min_y, min_z}, {min_x, min_y, max_z}, {min_x, max_y, max_z}, {min_x, max_y, min_z}}};
    default:
        return {{{max_x, min_y, min_z}, {max_x, min_y, max_z}, {max_x, max_y, max_z}, {max_x, max_y, min_z}}};
    }
}

bool expected_hit(const Hit& hit, const Pos& block, int facing) {
    return hit.block && hit.face == facing && hit.pos == block;
}

bool miss_or_target(const Hit& hit, const Pos& target) {
    return !hit.block || hit.pos == target;
}

// whether the eye is on the outer side of that face; no face always counts
bool face_visible(const Vec& eye, const Pos& pos, int facing) {
    if (facing == kNoFacing) {
        return true;
    }
    const Box bounds = cube(pos, 0.0);
    switch (facing) {
    case 1:
        return eye.y > bounds.high[1];
    case 0:
        return bounds.low[1] > eye.y;
    case 2:
        return bounds.low[2] > eye.z;
    case 3:
        return eye.z > bounds.high[2];
    case 4:
        return bounds.low[0] > eye.x;
    case 5:
        return eye.x > bounds.high[0];
    default:
        return false;
    }
}

// a ray from the middle of the enclosure's column at eye height reaches the face (or the block when there's no face)
bool can_trace_placement(World& world, const Pos& source, const Pos& target, int facing) {
    const Box bounds = cube(target, kContract);
    const Vec start{source.x + 0.5, world.eye_y(), source.z + 0.5};
    if (facing == kNoFacing) {
        return miss_or_target(world.raycast(start, closest_point(bounds, world.eye())), target);
    }
    for (const Vec& corner : face_corners(facing, bounds.low[0], bounds.low[1], bounds.low[2], bounds.high[0],
                                          bounds.high[1], bounds.high[2])) {
        if (miss_or_target(world.raycast(start, corner), target)) {
            return true;
        }
    }
    return false;
}

}

int horizontal_index(int facing) {
    switch (facing) {
    case 3:
        return 0;
    case 4:
        return 1;
    case 2:
        return 2;
    case 5:
        return 3;
    default:
        return -1;
    }
}

int facing_from_angle(double angle) {
    return kHorizontals[static_cast<int>(std::floor(angle / 90.0 + 0.5)) & 3];
}

Pos Pos::offset(int facing) const {
    if (facing < 0 || facing > 5) {
        return *this;
    }
    return {x + kOffsets[facing][0], y + kOffsets[facing][1], z + kOffsets[facing][2]};
}

std::size_t PosHash::operator()(const Pos& pos) const {
    return (static_cast<std::size_t>(static_cast<std::uint32_t>(pos.x)) * 73856093U) ^
        (static_cast<std::size_t>(static_cast<std::uint32_t>(pos.y)) * 19349663U) ^
        (static_cast<std::size_t>(static_cast<std::uint32_t>(pos.z)) * 83492791U);
}

Node::Node(Pos base, int support_facing, bool with_support) : base(base), support_facing(support_facing) {
    if (with_support) {
        support = base.up();
    }
}

bool Node::base_blocked(int facing) const {
    return std::find(blocked_base.begin(), blocked_base.end(), facing) != blocked_base.end();
}

bool Node::support_blocked(int facing) const {
    return std::find(blocked_support.begin(), blocked_support.end(), facing) != blocked_support.end();
}

void Node::block_base(int facing) {
    blocked_base.push_back(facing);
    occupied.insert(base.offset(facing));
}

void Node::block_support(int facing) {
    blocked_support.push_back(facing);
    if (support) {
        occupied.insert(support->offset(facing));
    }
}

World::World(std::uintptr_t actor, Vec feet, Box box, double eye_height, std::vector<Box> entities)
    : actor_(actor), feet_(feet), box_(box), eye_height_(eye_height), entities_(std::move(entities)) {
}

const std::string& World::name(const Pos& pos) {
    const auto found = names_.find(pos);
    if (found != names_.end()) {
        return found->second;
    }
    const std::uintptr_t block = sdk::world::block_at(sdk::LocalPlayer::from_address(actor_), pos.x, pos.y, pos.z);
    return names_.emplace(pos, block == 0 ? std::string() : sdk::world::block_name(block)).first->second;
}

void World::assume(const Pos& pos, std::string name) {
    names_[pos] = std::move(name);
}

void World::forget(const Pos& pos) {
    names_.erase(pos);
}

bool World::air(const Pos& pos) {
    const std::string_view block = bare(name(pos));
    return block == "air" || block.ends_with("_air");
}

bool World::replaceable(const Pos& pos) {
    if (air(pos)) {
        return true;
    }
    const std::string_view block = bare(name(pos));
    return std::any_of(std::begin(kReplaceable), std::end(kReplaceable), [&](std::string_view kind) {
        return block.find(kind) != std::string_view::npos;
    });
}

bool World::empty(const Pos& pos) {
    const std::string_view block = bare(name(pos));
    return air(pos) || block.find("water") != std::string_view::npos || block.find("lava") != std::string_view::npos ||
        block == "fire";
}

bool World::solid(const Pos& pos) {
    // a block we can't read is treated as solid, the same as the scaffold does
    const std::string& block = name(pos);
    return block.empty() || (!empty(pos) && sdk::world::is_solid(block));
}

bool World::bed(const Pos& pos) {
    const std::string_view block = bare(name(pos));
    return block == "bed" || block.ends_with("_bed");
}

bool World::interactive(const Pos& pos) {
    const std::string_view block = bare(name(pos));
    return std::any_of(std::begin(kInteractive), std::end(kInteractive), [&](std::string_view kind) {
        return block.find(kind) != std::string_view::npos;
    });
}

bool World::space_clear(const Pos& pos) const {
    const Box bounds = cube(pos, 0.0);
    return std::none_of(entities_.begin(), entities_.end(), [&](const Box& entity) {
        return overlaps(entity, bounds);
    });
}

bool World::entity_path_clear(const Box& bounds, const Vec& from, const Vec& to) const {
    for (const Box& entity : entities_) {
        if (!overlaps(entity, bounds)) {
            continue;
        }
        const Box border = grow(entity, kCollisionBorder);
        if (contains(border, from) || segment_hits(border, from, to)) {
            return false;
        }
    }
    return true;
}

bool World::inside_column(const Pos& pos) const {
    return box_.low[0] - 0.01 > pos.x && box_.high[0] + 0.01 < pos.x + 1 && box_.low[2] - 0.01 > pos.z &&
        box_.high[2] + 0.01 < pos.z + 1;
}

// walks the blocks along the segment and stops at the first one with something to hit
Hit World::raycast(const Vec& from, const Vec& to) {
    const double origin[3]{from.x, from.y, from.z};
    const double delta[3]{to.x - from.x, to.y - from.y, to.z - from.z};
    const double length = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    if (length < 1.0e-9) {
        return {};
    }
    double direction[3]{};
    int cell[3]{};
    int step[3]{};
    double next[3]{};
    double span[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        direction[axis] = delta[axis] / length;
        cell[axis] = static_cast<int>(std::floor(origin[axis]));
        step[axis] = direction[axis] > 0.0 ? 1 : -1;
        span[axis] = direction[axis] == 0.0 ? std::numeric_limits<double>::infinity() : std::abs(1.0 / direction[axis]);
        const double boundary = direction[axis] > 0.0 ? cell[axis] + 1.0 - origin[axis] : origin[axis] - cell[axis];
        next[axis] = direction[axis] == 0.0 ? std::numeric_limits<double>::infinity() : boundary * span[axis];
    }
    static constexpr int kFaces[3][2]{{5, 4}, {1, 0}, {3, 2}};
    for (int guard = 0; guard < 256; ++guard) {
        const int axis = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
        if (next[axis] > length) {
            break;
        }
        const double travelled = next[axis];
        cell[axis] += step[axis];
        next[axis] += span[axis];
        const Pos pos{cell[0], cell[1], cell[2]};
        if (!empty(pos)) {
            return {true,
                    pos,
                    kFaces[axis][step[axis] > 0 ? 1 : 0],
                    {origin[0] + direction[0] * travelled, origin[1] + direction[1] * travelled,
                     origin[2] + direction[2] * travelled}};
        }
    }
    return {};
}

std::vector<Target> find_placement_path(World& world, const Pos& origin, const Vec& eye, const Pos& current,
                                        int initial_facing, int incoming_facing, const Strategy<Target>& strategy,
                                        int depth) {
    if (depth > strategy.max_depth || !strategy.can_visit(current)) {
        return {};
    }
    if (!world.empty(current)) {
        if (world.replaceable(current) && can_trace_placement(world, origin, current, opposite(incoming_facing))) {
            Target target{current, opposite(incoming_facing), false, depth};
            return {target};
        }
        return {};
    }
    int index = horizontal_index(initial_facing);
    if (index == -1) {
        index = 0;
    }
    const int order[6]{0,
                       kHorizontals[index],
                       kHorizontals[(index + 1) % 4],
                       kHorizontals[(index + 3) % 4],
                       kHorizontals[(index + 2) % 4],
                       1};
    int best_score = std::numeric_limits<int>::max();
    std::vector<Target> best;
    for (const int next : order) {
        if (next == opposite(initial_facing)) {
            continue;
        }
        const Pos adjacent = current.offset(next);
        int target_facing = world.replaceable(adjacent) ? kNoFacing : opposite(next);
        if (!face_visible(eye, adjacent, target_facing)) {
            continue;
        }
        std::vector<Target> candidate;
        if (strategy.valid(adjacent)) {
            const bool nothing = world.empty(adjacent);
            if (!nothing && !can_trace_placement(world, origin, adjacent, target_facing)) {
                continue;
            }
            target_facing = nothing ? opposite(next) : target_facing;
            candidate.push_back({adjacent, target_facing, true, depth});
        } else {
            std::vector<Target> deeper =
                find_placement_path(world, origin, eye, adjacent, initial_facing, next, strategy, depth + 1);
            if (!deeper.empty()) {
                candidate = std::move(deeper);
                candidate.push_back({adjacent, opposite(next), true, depth});
            }
        }
        if (candidate.empty()) {
            continue;
        }
        const int score = strategy.score(candidate);
        if (!best.empty() && score >= best_score) {
            continue;
        }
        best = std::move(candidate);
        best_score = score;
    }
    return best;
}

std::vector<Node> find_node_path(const Pos& current, int incoming_facing, int initial_facing,
                                 const Strategy<Node>& strategy, int depth) {
    if (depth > strategy.max_depth || !strategy.can_visit(current)) {
        return {};
    }
    const int index = std::max(horizontal_index(initial_facing), 0);
    std::vector<int> order{kHorizontals[index], kHorizontals[index == 0 ? 3 : index - 1], kHorizontals[(index + 1) % 4],
                           kDown};
    if (incoming_facing != kNoFacing && incoming_facing != kDown && incoming_facing != initial_facing) {
        order = {kHorizontals[index]};
    }
    const int reverse_incoming = opposite(incoming_facing);
    int best_score = std::numeric_limits<int>::max();
    std::vector<Node> best;
    for (const int next : order) {
        if ((reverse_incoming != kNoFacing && next == reverse_incoming) || next == opposite(initial_facing)) {
            continue;
        }
        const Pos adjacent = current.offset(next);
        const bool with_support = incoming_facing == kNoFacing || incoming_facing != kDown;
        std::vector<Node> candidate;
        if (strategy.valid(adjacent)) {
            Node node(current, incoming_facing == kNoFacing ? kNoFacing : reverse_incoming, with_support);
            node.base_facing = next;
            candidate.push_back(std::move(node));
        } else {
            std::vector<Node> deeper = find_node_path(adjacent, next, initial_facing, strategy, depth + 1);
            if (!deeper.empty()) {
                Node node(current, incoming_facing == kNoFacing ? kNoFacing : reverse_incoming, with_support);
                node.base_facing = next;
                candidate = std::move(deeper);
                candidate.push_back(std::move(node));
            }
        }
        if (candidate.empty()) {
            continue;
        }
        const int score = strategy.score(candidate);
        if (!best.empty() && score >= best_score) {
            continue;
        }
        best = std::move(candidate);
        best_score = score;
    }
    return best;
}

std::optional<Vec> first_hit_point(World& world, const Vec& eye, const Target& target) {
    const Box bounds = cube(target.support, kContract);
    if (target.facing == kNoFacing) {
        return closest_point(cube(target.support, 0.0), eye);
    }
    const int* direction = kOffsets[target.facing];
    const double width = bounds.high[0] - bounds.low[0];
    const double depth = bounds.high[2] - bounds.low[2];
    const double height = bounds.high[1] - bounds.low[1];
    for (int inset = 0; inset <= 100; inset += 10) {
        const double scale = 1.0 - inset / 100.0;
        const double inset_x = width / 2.0 * scale;
        const double inset_y = depth / 2.0 * scale;
        const double inset_z = height / 2.0 * scale;
        const double min_x = bounds.low[0] + (direction[0] > 0 ? width : (direction[0] < 0 ? 0.0 : inset_x));
        const double min_y = bounds.low[1] + (direction[1] > 0 ? height : (direction[1] < 0 ? 0.0 : inset_y));
        const double min_z = bounds.low[2] + (direction[2] > 0 ? depth : (direction[2] < 0 ? 0.0 : inset_z));
        const double max_x = bounds.high[0] - (direction[0] < 0 ? width : (direction[0] > 0 ? 0.0 : inset_x));
        const double max_y = bounds.high[1] - (direction[1] < 0 ? height : (direction[1] > 0 ? 0.0 : inset_y));
        const double max_z = bounds.high[2] - (direction[2] < 0 ? depth : (direction[2] > 0 ? 0.0 : inset_z));
        for (const Vec& corner : face_corners(target.facing, min_x, min_y, min_z, max_x, max_y, max_z)) {
            if (expected_hit(world.raycast(eye, corner), target.support, target.facing)) {
                return corner;
            }
        }
    }
    return std::nullopt;
}

}
