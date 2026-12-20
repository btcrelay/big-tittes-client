#include "modules/misc/clutch/Planner.hpp"

#include "engine/math/Angle.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <functional>
#include <limits>

namespace bigtittes::engine::logic::clutch {
namespace {

using block_in::Hit;
using block_in::kDown;
using block_in::kNoFacing;
using block_in::kUp;

constexpr double kContract = 0.002;
// how far under the feet the ground probe looks for the block the player stands on
constexpr double kGroundProbe = 0.015625;
// the block every simulated placement pretends to be, the sim only cares that it is solid
constexpr const char* kSimulatedBlock = "minecraft:stone";
constexpr auto kRejectedFor = std::chrono::milliseconds(5000);

int floor_of(double value) {
    return static_cast<int>(std::floor(value));
}

double distance(const Vec& a, const Vec& b) {
    return std::sqrt((a.x - b.x) * (a.x - b.x) + (a.y - b.y) * (a.y - b.y) + (a.z - b.z) * (a.z - b.z));
}

// bedrock's standing motion isn't one exact value on every build, so standing is on the ground and not moving up
bool standing(const Body& body) {
    return body.on_ground && body.motion[1] <= 0.0;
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

constexpr int kOffsets[6][3]{{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};

// how far the view has to turn, both axes together
float rotation_distance(const Vec& source, const Vec& target, float yaw, float pitch) {
    const double dx = source.x - target.x;
    const double dz = source.z - target.z;
    const double dy = source.y - target.y;
    const double horizontal = std::sqrt(dx * dx + dz * dz);
    const auto target_yaw =
        static_cast<float>(std::atan2(-(target.x - source.x), target.z - source.z) * kDegreesPerRadian);
    const float yaw_delta = std::abs(wrap_degrees(target_yaw - yaw));
    const float target_pitch = wrap_degrees(static_cast<float>(std::atan2(dy, horizontal) * kDegreesPerRadian));
    const float pitch_delta = std::abs(wrap_degrees(target_pitch - pitch));
    return std::sqrt(yaw_delta * yaw_delta + pitch_delta * pitch_delta);
}

// the direction a coordinate delta points along, one facing per axis (-1 when it doesn't move on it)
std::array<int, 3> facings_towards(const Pos& from, const Pos& to) {
    const int dx = to.x - from.x;
    const int dy = to.y - from.y;
    const int dz = to.z - from.z;
    return {dx > 0 ? 5 : (dx < 0 ? 4 : -1), dy > 0 ? kUp : (dy < 0 ? kDown : -1), dz > 0 ? 3 : (dz < 0 ? 2 : -1)};
}

// walks from the support block straight towards the landing block, one axis step a
// click, keeping the cheapest path by the clutch's score. the cache is keyed by block only, on purpose: a block reached twice reuses its first answer
class SearchPlanner {
public:
    SearchPlanner(World& world, int max_depth, std::function<int(const std::vector<Target>&)> score)
        : world_(world), max_depth_(max_depth), score_(std::move(score)) {
    }

    std::optional<std::vector<Target>> find_path(const Pos& start, const Pos& destination) {
        cache_.clear();
        return find(start, destination, 0, {});
    }

private:
    std::optional<std::vector<Target>> find(const Pos& current, const Pos& destination, int depth,
                                            const std::vector<Target>& path) {
        if (const auto cached = cache_.find(current); cached != cache_.end()) {
            return cached->second;
        }
        if (depth > max_depth_) {
            return std::nullopt;
        }
        std::vector<Target> candidates;
        for (const int facing : facings_towards(current, destination)) {
            if (facing == -1 || !world_.replaceable(current.offset(facing))) {
                continue;
            }
            Target target;
            target.support = current;
            target.facing = facing;
            target.depth = depth;
            candidates.push_back(target);
        }
        std::stable_sort(candidates.begin(), candidates.end(), [&](const Target& first, const Target& second) {
            return score_with(path, first) < score_with(path, second);
        });
        std::optional<std::vector<Target>> best;
        int best_score = std::numeric_limits<int>::max();
        for (const Target& candidate : candidates) {
            const Pos next = candidate.placed();
            std::vector<Target> candidate_path = path;
            candidate_path.push_back(candidate);
            if (next == destination) {
                best = std::move(candidate_path);
                break;
            }
            const auto deeper = find(next, destination, depth + 1, candidate_path);
            if (deeper && !deeper->empty()) {
                candidate_path = *deeper;
            }
            if (candidate_path.empty()) {
                break;
            }
            const int score = score_(candidate_path);
            if (!best || score < best_score) {
                best = std::move(candidate_path);
                best_score = score;
            }
        }
        cache_[current] = best;
        return best;
    }

    int score_with(const std::vector<Target>& path, const Target& candidate) const {
        std::vector<Target> extended = path;
        extended.push_back(candidate);
        return score_(extended);
    }

    World& world_;
    int max_depth_;
    std::function<int(const std::vector<Target>&)> score_;
    std::unordered_map<Pos, std::optional<std::vector<Target>>, PosHash> cache_;
};

}

std::optional<std::vector<Target>> search_path(World& world, const Pos& start, const Pos& destination, int max_depth,
                                               std::function<int(const std::vector<Target>&)> score) {
    SearchPlanner planner(world, max_depth, std::move(score));
    return planner.find_path(start, destination);
}

Path::Placement::Placement(int facing, std::deque<Target> targets) : facing(facing), pending(std::move(targets)) {
    for (const Target& target : pending) {
        positions.insert(target.placed());
    }
    expected = static_cast<int>(pending.size());
}

void Path::Placement::add(const std::deque<Target>& targets) {
    pending.insert(pending.end(), targets.begin(), targets.end());
    for (const Target& target : targets) {
        positions.insert(target.placed());
    }
    expected += static_cast<int>(targets.size());
}

void Path::fail(const std::string& reason) {
    if (failure) {
        return;
    }
    failure = reason + " (Left: " + std::to_string(pending_count()) + ")";
    hit_vector.reset();
    placement.reset();
}

bool face_visible(const Vec& eye, const Pos& block, int facing) {
    switch (facing) {
    case kNoFacing:
        return true;
    case 1:
        return eye.y > block.y + 1.0;
    case 0:
        return block.y > eye.y;
    case 2:
        return block.z > eye.z;
    case 3:
        return eye.z > block.z + 1.0;
    case 4:
        return block.x > eye.x;
    case 5:
        return eye.x > block.x + 1.0;
    default:
        return false;
    }
}

Vec closest_point(const Pos& block, const Vec& point) {
    return {std::clamp(point.x, static_cast<double>(block.x), block.x + 1.0),
            std::clamp(point.y, static_cast<double>(block.y), block.y + 1.0),
            std::clamp(point.z, static_cast<double>(block.z), block.z + 1.0)};
}

// corners of the face, shrinking inwards 10% at a time, the one needing the
// smallest turn that a ray really lands on
std::optional<Vec> closest_hit_point(World& world, const Vec& eye, const Target& target, float yaw, float pitch,
                                     double maximum_distance) {
    const Pos& support = target.support;
    if (target.facing == kNoFacing) {
        return closest_point(support, eye);
    }
    const double low[3]{support.x + kContract, support.y + kContract, support.z + kContract};
    const double high[3]{support.x + 1.0 - kContract, support.y + 1.0 - kContract, support.z + 1.0 - kContract};
    const double limit = maximum_distance + 1.0e-4;
    const double dx = std::max(0.0, std::max(low[0] - eye.x, eye.x - high[0]));
    const double dy = std::max(0.0, std::max(low[1] - eye.y, eye.y - high[1]));
    const double dz = std::max(0.0, std::max(low[2] - eye.z, eye.z - high[2]));
    if (dx * dx + dy * dy + dz * dz > limit * limit) {
        return std::nullopt;
    }
    const int* direction = kOffsets[target.facing];
    const double width = high[0] - low[0];
    const double depth = high[2] - low[2];
    const double height = high[1] - low[1];
    double best_distance = std::numeric_limits<double>::max();
    std::optional<Vec> best;
    for (int horizontal_inset = 0; horizontal_inset <= 70; horizontal_inset += 10) {
        const double horizontal_scale = 1.0 - horizontal_inset / 100.0;
        const double inset_x = width / 2.0 * horizontal_scale;
        const double inset_z = depth / 2.0 * horizontal_scale;
        const double min_x = low[0] + (direction[0] > 0 ? width : (direction[0] < 0 ? 0.0 : inset_x));
        const double min_z = low[2] + (direction[2] > 0 ? depth : (direction[2] < 0 ? 0.0 : inset_z));
        const double max_x = high[0] - (direction[0] < 0 ? width : (direction[0] > 0 ? 0.0 : inset_x));
        const double max_z = high[2] - (direction[2] < 0 ? depth : (direction[2] > 0 ? 0.0 : inset_z));
        for (int vertical_inset = 0; vertical_inset <= 70; vertical_inset += 10) {
            const double vertical_scale = 1.0 - vertical_inset / 100.0;
            const double inset_y = height / 2.0 * vertical_scale;
            const double min_y = low[1] + (direction[1] > 0 ? height : (direction[1] < 0 ? 0.0 : inset_y));
            const double max_y = high[1] - (direction[1] < 0 ? height : (direction[1] > 0 ? 0.0 : inset_y));
            bool skip_layer = false;
            for (const Vec& corner : face_corners(target.facing, min_x, min_y, min_z, max_x, max_y, max_z)) {
                if (distance(eye, corner) > limit) {
                    continue;
                }
                const double turn = rotation_distance(eye, corner, yaw, pitch);
                if (turn >= best_distance || turn <= 0.5) {
                    // a bad outer corner skips the rest of that layer
                    if (vertical_inset == 0) {
                        skip_layer = true;
                        break;
                    }
                    continue;
                }
                const Hit hit = world.raycast(eye, corner);
                if (!hit.block || hit.face != target.facing || !(hit.pos == support)) {
                    continue;
                }
                best_distance = turn;
                best = corner;
                if (best_distance < 1.0) {
                    return best;
                }
            }
            if (skip_layer) {
                continue;
            }
        }
    }
    return best;
}

Hit trace(World& world, const Vec& eye, float yaw, float pitch, double reach) {
    const Vec direction = look(yaw, pitch);
    return world.raycast(eye, {eye.x + direction.x * reach, eye.y + direction.y * reach, eye.z + direction.z * reach});
}

bool hit_places(const Hit& hit, const Target& target) {
    if (!hit.block) {
        return false;
    }
    if (hit.pos == target.support) {
        const int required = target.offset_from_support ? target.facing : kNoFacing;
        return required == kNoFacing || required == hit.face;
    }
    return target.placed() == hit.pos.offset(hit.face);
}

void Planner::reject_placement(const Pos& pos) {
    rejected_placements_.emplace_back(pos, Clock::now());
}

bool Planner::placement_rejected(const Pos& pos) {
    const auto now = Clock::now();
    std::erase_if(rejected_placements_, [&](const auto& entry) {
        return now - entry.second > kRejectedFor;
    });
    return std::any_of(rejected_placements_.begin(), rejected_placements_.end(), [&](const auto& entry) {
        return entry.first == pos;
    });
}

std::optional<Strafe> Planner::strafe_state(float view_yaw, float target_yaw, bool forward, bool back, bool left,
                                            bool right) const {
    if (!forward && !back && !left && !right) {
        return std::nullopt;
    }
    Strafe state;
    state.original = {forward, back, left, right, false, false};
    const float walking = movement_yaw(view_yaw, forward, back, left, right);
    const float radians =
        wrap_degrees(wrap_degrees(walking) - target_yaw) * static_cast<float>(kRadiansPerDegree);
    const float forward_part = std::cos(radians);
    const float right_part = -std::sin(radians);
    constexpr double kThreshold = 0.45F;
    state.corrected = {forward_part >= kThreshold, forward_part <= -kThreshold, right_part <= -kThreshold,
                       right_part >= kThreshold, false, false};
    return state;
}

bool Planner::leaves_target(World& world, const Body& body, const Keys& keys, const Path& path) const {
    Simulation simulation(world, body, keys);
    simulation.restore_snapshot_input();
    bool leaves = false;
    bool was_on_ground = body.on_ground;
    const Body& simulated = simulation.body();
    for (int tick = 0; tick < 10; ++tick) {
        simulation.tick();
        if (simulated.on_ground) {
            const bool inside_x = simulated.x > path.target.x && simulated.x < path.target.x + 1;
            const bool inside_z = simulated.z > path.target.z && simulated.z < path.target.z + 1;
            if (std::abs(simulated.motion[0]) < 0.005 && std::abs(simulated.motion[2]) < 0.005 && inside_x &&
                inside_z) {
                leaves = false;
                break;
            }
        } else if (was_on_ground) {
            leaves = true;
            break;
        }
        was_on_ground = simulated.on_ground;
    }
    return leaves;
}

std::optional<Pos> Planner::landing_block(World& world, const Settings& settings, int max_ticks, const Body& live,
                                          std::vector<Vec>* positions) {
    Simulation simulation(world, live, graph);
    simulation.restore_snapshot_input();
    if (positions != nullptr) {
        positions->push_back(simulation.position());
    }
    const bool return_final = !settings.on_void;
    const int required_ground_ticks = settings.on_more_than ? 3 : 1;
    const Body& body = simulation.body();
    int grounded = 0;
    std::optional<Pos> landing;
    for (int tick = 0; tick <= max_ticks; ++tick) {
        simulation.tick();
        if (positions != nullptr) {
            positions->push_back(simulation.position());
        }
        const Pos below{floor_of(body.x), floor_of(body.y - kGroundProbe), floor_of(body.z)};
        // water and cobweb end a fall without any ground, so they count as a landing
        const std::string& name = world.name(below);
        const bool water = name.find("water") != std::string::npos;
        const bool special = water || name.find("web") != std::string::npos;
        if (body.on_ground || special) {
            ++grounded;
            if (!landing) {
                landing = below;
            }
            if (grounded >= required_ground_ticks || water) {
                return landing;
            }
        } else {
            landing.reset();
            grounded = 0;
        }
        if (body.y <= kWorldBottom) {
            return std::nullopt;
        }
    }
    if (return_final) {
        return Pos{floor_of(body.x), floor_of(body.y) - 1, floor_of(body.z)};
    }
    return std::nullopt;
}

bool Planner::fall_triggered(World& world, const Settings& settings, const Body& live, const Status& status) {
    if (live.on_ground && live.motion[1] < 0.0 && !status.leaving_edge) {
        return false;
    }
    if (status.in_liquid || status.on_ladder) {
        return false;
    }
    if (!settings.on_void && !settings.on_lethal_fall && !settings.on_more_than) {
        return false;
    }
    const auto landing = landing_block(world, settings, 50, live, nullptr);
    bool void_fall = false;
    bool lethal = false;
    bool exceeds = false;
    if (landing) {
        if (settings.on_lethal_fall && live.y - landing->y - 3.0 > status.health) {
            lethal = true;
        }
        if (settings.on_more_than && live.y - (landing->y + 1) >= settings.blocks) {
            exceeds = true;
        }
    } else {
        void_fall = settings.on_void;
    }
    return void_fall || lethal || exceeds;
}

int Planner::score_placement_path(const std::vector<Vec>& positions, const std::vector<Target>& path) const {
    if (path.empty()) {
        return std::numeric_limits<int>::max();
    }
    // the last click is checked first
    std::vector<Target> remaining(path.begin(), path.end());
    bool none_reached = true;
    double score = static_cast<double>(path.size()) * 100.0;
    for (const Vec& position : positions) {
        if (remaining.empty()) {
            break;
        }
        const Target& target = remaining.back();
        // scored from the simulated feet, not the eyes: stricter for top faces
        const Vec eye = position;
        const Pos placed = target.placed();
        if (face_visible(eye, target.support, target.facing)) {
            remaining.pop_back();
            none_reached = false;
        } else {
            score += 100000.0;
        }
        score += distance(eye, {placed.x + 0.5, eye.y, placed.z + 0.5}) * 50000.0;
    }
    score += static_cast<double>(remaining.size()) * 100000.0;
    if (none_reached) {
        return std::numeric_limits<int>::max();
    }
    return static_cast<int>(std::min(score, static_cast<double>(std::numeric_limits<int>::max())));
}

void Planner::plan_placement_search(Path& path, World& world, const std::vector<Vec>& positions) {
    if (path.placement) {
        return;
    }
    const int horizontal = std::abs(path.start.x - path.target.x);
    const int lateral = std::abs(path.start.z - path.target.z);
    const int vertical = std::abs(path.start.y - path.target.y);
    if (!world.replaceable(path.target)) {
        return;
    }
    const auto found = search_path(world, path.start, path.target, horizontal + lateral + vertical,
                                   [&](const std::vector<Target>& candidate) {
                                       return score_placement_path(positions, candidate);
                                   });
    if (found && !found->empty()) {
        path.placement.emplace(found->back().facing, std::deque<Target>(found->begin(), found->end()));
    }
}

double Planner::sort_cost(const Vec& player, const Path& path) const {
    const Pos& target = path.target;
    const Pos& start = path.start;
    const int horizontal = std::abs(start.x - target.x) + std::abs(start.z - target.z);
    double cost = horizontal * 100.0;
    if (target.y > start.y) {
        cost -= (target.y - start.y) * 200.0;
    }
    if (recently_clutched) {
        cost += std::hypot(start.x + 0.5 - player.x, start.z + 0.5 - player.z) * 1000.0;
    }
    return cost + std::abs(start.y + 1 - fall_target_y) * 200.0;
}

std::optional<Target> Planner::resolve_target(Path& path, World& world, bool) {
    while (path.placement && !path.placement->pending.empty()) {
        const Target candidate = path.placement->pending.front();
        if (world.replaceable(candidate.support) && (candidate.offset_from_support || world.solid(candidate.support))) {
            path.fail("Block to click on was removed");
            return std::nullopt;
        }
        const Pos placed = candidate.placed();
        if (world.replaceable(placed)) {
            if (world.space_clear(placed)) {
                return candidate;
            }
            path.fail("Entity blocking placement");
            return std::nullopt;
        }
        path.hit_vector.reset();
        path.placement->pending.pop_front();
    }
    return std::nullopt;
}

bool Planner::can_place_on_target(World& world, const Target& target, const Simulation& simulation) const {
    const Body& body = simulation.body();
    const Box box = body.box();
    const Pos placed = target.placed();
    if (box.high[0] > placed.x && box.low[0] < placed.x + 1.0 && box.high[1] > placed.y &&
        box.low[1] < placed.y + 1.0 && box.high[2] > placed.z && box.low[2] < placed.z + 1.0) {
        return false;
    }
    // traced short (3 blocks) so a planned click is never at the edge of reach
    return hit_places(trace(world, body.eye(), simulation.aim_yaw(), simulation.aim_pitch(), 3.0), target);
}

Aim Planner::build_aim(const Settings& settings, const Body& body, const Vec& eye, const Vec& target,
                       const std::optional<Aim>& existing, int ticks) const {
    Aim controller;
    if (existing) {
        controller = *existing;
    } else if (settings.silent_aim && aim) {
        controller.yaw = aim->yaw;
        controller.pitch = aim->pitch;
    } else {
        controller.yaw = body.yaw;
        controller.pitch = body.pitch;
    }
    float target_yaw = 0.0F;
    float target_pitch = 0.0F;
    rotation_to(eye, target, controller.yaw, target_yaw, target_pitch);
    controller.set_target(target_yaw, target_pitch);
    const float yaw_distance = std::abs(wrap_degrees(target_yaw - controller.yaw));
    const float pitch_distance = std::abs(target_pitch - controller.pitch);
    float speed = (yaw_distance + pitch_distance) / kSpeedScale / static_cast<float>(std::max(ticks, 1));
    const float maximum = 15.0F + 85.0F * (static_cast<float>(settings.speed) / 10.0F);
    speed = std::min(maximum + static_cast<float>(static_cast<int>(body.y * 100.0) % 5), speed);
    controller.speed = speed;
    controller.linear = false;
    controller.travelled = 0.0F;
    return controller;
}

int Planner::simulate_placement_tick(World& world, const Settings& settings, Path& path, Target& target,
                                     const Body& body, const Keys& keys, float yaw, float pitch) {
    Simulation simulation(world, body, keys);
    if (counter_motion) {
        simulation.set_forward_only();
    } else {
        simulation.restore_snapshot_input();
    }
    Body& simulated = simulation.body();
    simulated.yaw = yaw;
    simulated.pitch = pitch;
    if (forcing_counter_motion && !taking_knockback && standing(body)) {
        simulation.clear_input();
    }
    const double eye_height = body.eye_height;
    bool facing_away = false;
    bool reached = false;
    int ticks = 0;
    while (ticks < 6) {
        ++ticks;
        const Vec position = simulation.position();
        const Vec eye{position.x, position.y + eye_height, position.z};
        if (face_visible(eye, target.support, target.facing)) {
            const auto hit = closest_hit_point(world, eye, target, yaw, pitch, std::numeric_limits<double>::infinity());
            if (hit && distance(eye, *hit) <= 5.0) {
                reached = true;
                target.hit_point = *hit;
                path.hit_vector = eye;
                break;
            }
        }
        const double target_x = target.support.x + 0.5;
        const double target_z = target.support.z + 0.5;
        float to_yaw = 0.0F;
        float to_pitch = 0.0F;
        rotation_to(eye, {target_x, eye.y, target_z}, yaw, to_yaw, to_pitch);
        facing_away = std::abs(wrap_degrees(to_yaw - yaw)) > 110.0F;
        if (position.y <= path.target.y) {
            break;
        }
        std::optional<Strafe> strafe;
        if (!settings.silent_aim) {
            strafe = strafe_state(simulated.yaw, place_yaw, graph.forward, graph.back, graph.left, graph.right);
            if (strafe) {
                simulation.set_directional(strafe->corrected.forward, strafe->corrected.back, strafe->corrected.left,
                                           strafe->corrected.right);
            }
        }
        simulation.tick();
        if (strafe) {
            simulation.set_directional(strafe->original.forward, strafe->original.back, strafe->original.left,
                                       strafe->original.right);
        }
    }
    const Vec final_position = simulation.position();
    if (reached) {
        path.hit_vector = Vec{final_position.x, final_position.y + eye_height, final_position.z};
        if (target.support == path.start && body.on_ground) {
            return facing_away ? 2 : 1;
        }
        return ticks;
    }
    const Pos placed = target.placed();
    const Vec fallback{placed.x + 0.5, body.y + eye_height, placed.z + 0.5};
    const auto hit = closest_hit_point(world, fallback, target, yaw, pitch, std::numeric_limits<double>::infinity());
    path.hit_vector = fallback;
    target.hit_point = hit ? *hit : closest_point(target.support, fallback);
    return 2;
}

std::optional<Path> Planner::compute_path(World& world, const Settings& settings, const Body& live) {
    rejected.clear();
    placeable.clear();
    graph_map.clear();
    place_yaw = saved_yaw != -999.0 ? static_cast<float>(saved_yaw) : live.yaw;
    original_yaw = place_yaw;
    counter_motion = false;
    forcing_counter_motion = false;
    auto path = search(world, settings, live);
    if (path && !path->failed() && settings.limit_blocks) {
        const int required = path->pending_count();
        if (required > settings.max_blocks) {
            path->fail("Requires " + std::to_string(required) + " blocks (max: " + std::to_string(settings.max_blocks) +
                       ")");
        }
    }
    return path;
}

std::optional<Path> Planner::search(World& world, const Settings& settings, const Body& live) {
    Simulation simulation(world, live, graph);
    const Snapshot initial = simulation.snapshot();
    std::vector<Vec> positions;
    const Body& body = simulation.body();
    const bool staircase = staircase_queued && body.motion[1] > 0.0;
    if (staircase) {
        fall_target_y = live.y + body.motion[1];
    }

    int estimated_ticks = 0;
    double estimated_y = body.y;
    double estimated_motion = body.motion[1];
    const bool distant_target = std::abs(fall_target_y - live.y) > 1.0;
    while (estimated_ticks < 20) {
        estimated_y += estimated_motion;
        if (!distant_target && estimated_y < fall_target_y) {
            break;
        }
        estimated_motion = (estimated_motion - 0.08) * static_cast<double>(0.98F);
        ++estimated_ticks;
    }

    const double initial_motion_y = body.motion[1];
    bool initially_grounded = body.on_ground;
    simulation.restore_snapshot_input();
    const double before_x = body.x;
    const double before_z = body.z;
    simulation.tick();
    double projected_x = body.x - before_x;
    double projected_z = body.z - before_z;
    double projected_motion_x = body.motion[0];
    double projected_motion_z = body.motion[2];
    simulation.apply(initial);
    for (int tick = 0; tick < estimated_ticks - 1; ++tick) {
        const double friction =
            (initially_grounded && initial_motion_y > 0.0 ? static_cast<double>(0.6F) : 1.0) * static_cast<double>(0.91F);
        if (std::abs(projected_motion_x) < 0.005) {
            projected_motion_x = 0.0;
        }
        if (std::abs(projected_motion_z) < 0.005) {
            projected_motion_z = 0.0;
        }
        projected_x += projected_motion_x;
        projected_z += projected_motion_z;
        projected_motion_x *= friction;
        projected_motion_z *= friction;
        initially_grounded = false;
    }
    const int estimated_blocks = static_cast<int>(std::round(std::sqrt(projected_x * projected_x + projected_z * projected_z)));
    const Keys held = graph;
    if (estimated_blocks >= 4) {
        // clutch isn't possible standing still: walk against the motion
        graph.jump = taking_knockback && graph.jump;
        graph.forward = true;
        graph.back = false;
        graph.left = false;
        graph.right = false;
        counter_motion = true;
        forcing_counter_motion = true;
        place_yaw = movement_yaw(live.yaw, held.forward, held.back, held.left, held.right);
    } else {
        forcing_counter_motion = false;
        counter_motion = false;
    }
    simulation.set_snapshot(graph);
    if (counter_motion) {
        simulation.set_forward_only();
    } else {
        simulation.restore_snapshot_input();
    }

    const double motion_x = body.motion[0];
    const double motion_z = body.motion[2];
    const Pos below{floor_of(body.x), floor_of(body.y - kGroundProbe), floor_of(body.z)};
    const bool above_block = !world.replaceable(below);
    const Vec eye = body.eye();
    Vec rotation_target;
    if (forcing_counter_motion) {
        rotation_target = {eye.x - motion_x, eye.y, eye.z - motion_z};
    } else {
        const Vec direction = look(body.yaw, body.pitch);
        rotation_target = {eye.x + direction.x * 5.0, eye.y + direction.y * 5.0, eye.z + direction.z * 5.0};
    }
    simulation.set_aim(build_aim(settings, body, eye, rotation_target, std::nullopt, 1), settings.silent_aim);

    std::unordered_map<Pos, double, PosHash> path_scores;
    constexpr int kMaxRadius = 4;
    const int initial_radius = above_block ? 1 : kMaxRadius;
    Vec simulated_position = simulation.position();
    positions.push_back(simulated_position);
    const int lowest_offset = live.on_ground ? -2 : (live.motion[1] > 0.0 ? -3 : -1);
    int simulated_ticks = 0;
    for (int tick = 0; tick <= std::max(estimated_ticks, 15); ++tick) {
        const double feet = body.box().low[1];
        ++simulated_ticks;
        for (int y_offset = 0; y_offset >= lowest_offset; --y_offset) {
            for (int radius = 0; radius < kMaxRadius; ++radius) {
                const int min_x = motion_x >= 0.0 ? -initial_radius : -radius;
                const int max_x = motion_x >= 0.0 ? radius : initial_radius;
                const int min_z = motion_z >= 0.0 ? -initial_radius : -radius;
                const int max_z = motion_z >= 0.0 ? radius : initial_radius;
                for (int x_offset = min_x; x_offset <= max_x; ++x_offset) {
                    for (int z_offset = min_z; z_offset <= max_z; ++z_offset) {
                        if (std::abs(x_offset) != radius && std::abs(z_offset) != radius) {
                            continue;
                        }
                        const Pos candidate{floor_of(body.x) + x_offset, floor_of(body.y) + y_offset,
                                            floor_of(body.z) + z_offset};
                        if (rejected.contains(candidate)) {
                            continue;
                        }
                        // skip air (unless already known placeable), liquids and blocks that don't collide
                        const bool liquid = world.empty(candidate) && !world.air(candidate);
                        if ((!placeable.contains(candidate) && world.air(candidate)) || liquid ||
                            !world.solid(candidate)) {
                            rejected.insert(candidate);
                            continue;
                        }
                        if (candidate.y + 1 > feet) {
                            continue;
                        }
                        const bool can_place = placeable.contains(candidate) ||
                            (!world.replaceable(candidate) && !world.interactive(candidate));
                        if (!can_place) {
                            rejected.insert(candidate);
                            continue;
                        }
                        placeable.insert(candidate);
                        const Vec center{candidate.x + 0.5, candidate.y + 0.5, candidate.z + 0.5};
                        const Vec simulated_eye{simulated_position.x, simulated_position.y + body.eye_height,
                                                simulated_position.z};
                        float yaw = 0.0F;
                        float pitch = 0.0F;
                        rotation_to(simulated_eye, center, simulation.aim_yaw(), yaw, pitch);
                        double yaw_distance = std::abs(wrap_degrees(yaw - simulation.aim_yaw()));
                        if (yaw_distance > 120.0) {
                            yaw_distance = std::abs(wrap_degrees(yaw_distance + 180.0));
                        }
                        graph_map.try_emplace(candidate);
                        const auto previous = path_scores.find(candidate);
                        if (previous == path_scores.end() || yaw_distance < previous->second) {
                            path_scores[candidate] = yaw_distance;
                        }
                    }
                }
            }
        }

        std::optional<Strafe> strafe;
        if (!settings.silent_aim) {
            strafe = strafe_state(body.yaw, place_yaw, graph.forward, graph.back, graph.left, graph.right);
            if (strafe) {
                simulation.set_directional(strafe->corrected.forward, strafe->corrected.back, strafe->corrected.left,
                                           strafe->corrected.right);
            }
        }
        simulation.tick();
        if (strafe) {
            simulation.set_directional(strafe->original.forward, strafe->original.back, strafe->original.left,
                                       strafe->original.right);
        }
        simulation.finish();
        simulated_position = simulation.position();
        positions.push_back(simulated_position);
        if (body.motion[1] <= 0.0) {
            const int landing_y = floor_of(body.y) - 1;
            const Pos landing{floor_of(body.x), landing_y, floor_of(body.z)};
            for (auto& [support, landings] : graph_map) {
                const bool valid_height = staircase ? landing_y >= support.y : landing_y == support.y;
                const int distance_to = std::abs(support.x - landing.x) + std::abs(support.z - landing.z) +
                    std::abs(support.y - landing.y) - 1;
                if (distance_to <= simulated_ticks && valid_height && !(support == landing)) {
                    landings.insert(landing);
                }
            }
        }
        if (body.y <= kWorldBottom) {
            break;
        }
    }

    const Vec player{live.x, live.y, live.z};
    std::vector<Path> candidates;
    for (const auto& [support, score] : path_scores) {
        const auto landings = graph_map.find(support);
        if (landings == graph_map.end() || landings->second.empty()) {
            continue;
        }
        std::vector<Path> support_paths;
        for (const Pos& landing : landings->second) {
            for (const int facing : facings_towards(support, landing)) {
                if (facing == -1) {
                    continue;
                }
                const Pos placed = support.offset(facing);
                if (placement_rejected(placed) || !world.replaceable(placed)) {
                    continue;
                }
                Path path;
                path.start = support;
                path.target = landing;
                support_paths.push_back(std::move(path));
                break;
            }
        }
        if (support_paths.empty()) {
            continue;
        }
        std::stable_sort(support_paths.begin(), support_paths.end(), [&](const Path& first, const Path& second) {
            return sort_cost(player, first) < sort_cost(player, second);
        });
        candidates.push_back(std::move(support_paths.front()));
    }
    if (candidates.empty()) {
        return std::nullopt;
    }
    std::stable_sort(candidates.begin(), candidates.end(), [&](const Path& first, const Path& second) {
        return sort_cost(player, first) < sort_cost(player, second);
    });
    int checked = 0;
    for (Path& candidate : candidates) {
        if (checked > 3) {
            break;
        }
        plan_placement_search(candidate, world, positions);
        if (!candidate.placement || candidate.placement->pending.empty()) {
            continue;
        }
        ++checked;
        candidate.tick_limit = estimated_ticks;
        const int extra_fall_ticks = candidate.target.y < live.y
            ? static_cast<int>(std::ceil((live.y - candidate.target.y) / 0.08))
            : 7;
        auto result = simulate_path(world, settings, estimated_ticks + std::min(extra_fall_ticks, 25), candidate, live);
        if (result && !result->failed()) {
            return result;
        }
    }
    if (candidates.front().failed()) {
        return candidates.front();
    }
    return std::nullopt;
}

std::optional<Path> Planner::simulate_path(World& world, const Settings& settings, int max_ticks, Path& path,
                                           const Body& live) {
    Simulation simulation(world, live, graph);
    if (counter_motion) {
        simulation.set_forward_only();
    } else {
        simulation.restore_snapshot_input();
    }
    const Body& body = simulation.body();
    const int initial_count = static_cast<int>(path.placement->pending.size());
    bool landed = false;
    Path simulated;
    simulated.start = path.start;
    simulated.target = path.target;
    simulated.placement = path.placement;
    simulated.positions.push_back(simulation.position());
    // only a silent aim carries the live rotation into the sim, a visible one starts from the body
    if (aim && settings.silent_aim) {
        simulation.set_aim(aim, true);
    }
    std::vector<Pos> assumed;
    int grounded = 0;
    int remaining_knockback = knockback_ticks;
    bool knockback_settled = false;
    bool finished = false;
    bool extended = false;
    for (int tick = 0; tick <= max_ticks; ++tick) {
        const Snapshot tick_graph = simulation.snapshot();
        if (body.on_ground) {
            const bool would_leave = leaves_target(world, body, tick_graph.keys, simulated);
            if (++grounded >= 5 || !would_leave) {
                finished = true;
                break;
            }
        } else {
            grounded = 0;
        }

        std::optional<Target> target;
        float current_yaw = live.yaw;
        if (simulated.placement) {
            target = resolve_target(simulated, world, true);
            if (target) {
                current_yaw = simulation.aim() ? simulation.aim()->yaw : live.yaw;
                if (can_place_on_target(world, *target, simulation)) {
                    const Pos placed = target->placed();
                    world.assume(placed, kSimulatedBlock);
                    assumed.push_back(placed);
                    if (simulated.placement) {
                        target.reset();
                        auto& pending = simulated.placement->pending;
                        if (!pending.empty()) {
                            pending.pop_front();
                        }
                        if (pending.empty() && initial_count > 3 && !counter_motion && !graph.jump &&
                            leaves_target(world, body, tick_graph.keys, simulated)) {
                            // where the player ends up walking: extend the platform under it when that's close
                            Simulation landing(world, body, tick_graph.keys);
                            landing.restore_snapshot_input();
                            bool was = body.on_ground;
                            for (int step = 0; step < 10; ++step) {
                                landing.tick();
                                if (!landing.body().on_ground && was) {
                                    break;
                                }
                                was = landing.body().on_ground;
                            }
                            const int landing_x = floor_of(landing.body().x);
                            const int landing_z = floor_of(landing.body().z);
                            const int delta_x = landing_x - simulated.target.x;
                            const int delta_z = landing_z - simulated.target.z;
                            if (std::abs(delta_x) + std::abs(delta_z) < 3) {
                                Path extension;
                                extension.start = simulated.target;
                                extension.target = {landing_x, simulated.target.y, landing_z};
                                plan_placement_search(extension, world, {});
                                if (extension.placement && !extension.placement->pending.empty()) {
                                    pending.insert(pending.end(), extension.placement->pending.begin(),
                                                   extension.placement->pending.end());
                                    path.placement->add(extension.placement->pending);
                                    path.target = extension.target;
                                    extended = true;
                                }
                            }
                        }
                        while (simulated.placement && !simulated.placement->pending.empty()) {
                            const Target candidate = simulated.placement->pending.front();
                            const Pos candidate_block = candidate.placed();
                            if (world.replaceable(candidate_block)) {
                                if (world.space_clear(candidate_block)) {
                                    target = candidate;
                                    break;
                                }
                                simulated.fail("[SIM] Entity collision");
                                break;
                            }
                            simulated.hit_vector.reset();
                            simulated.placement->pending.pop_front();
                        }
                        if (!target && forcing_counter_motion && simulation.aim()) {
                            const float target_yaw = taking_knockback ? original_yaw : place_yaw;
                            const float yaw_distance = std::abs(wrap_degrees(target_yaw - current_yaw));
                            simulation.aim()->speed = yaw_distance / kSpeedScale / 3.0F;
                            simulation.aim()->set_target(target_yaw, simulation.aim()->target_pitch);
                        }
                    }
                }
            } else if (simulated.placement && simulated.expected_count() > max_ticks) {
                break;
            }
        }

        const bool was_on_ground = body.on_ground;
        std::optional<Strafe> strafe;
        const float walking_yaw = taking_knockback && knockback_settled ? original_yaw : place_yaw;
        if (simulation.aim() && !settings.silent_aim) {
            strafe = strafe_state(body.yaw, walking_yaw, graph.forward, graph.back, graph.left, graph.right);
            if (strafe) {
                simulation.set_directional(strafe->corrected.forward, strafe->corrected.back, strafe->corrected.left,
                                           strafe->corrected.right);
            }
        }
        simulation.tick(false);
        if (strafe) {
            simulation.set_directional(strafe->original.forward, strafe->original.back, strafe->original.left,
                                       strafe->original.right);
        }
        if (!was_on_ground && body.on_ground && floor_of(body.y) >= simulated.target.y + 1) {
            landed = true;
            if (!forcing_counter_motion || (taking_knockback && graph.jump)) {
                finished = true;
            }
        } else if (was_on_ground && !body.on_ground && extended) {
            finished = false;
        }
        if (taking_knockback && (body.on_ground || --remaining_knockback == 0)) {
            knockback_settled = true;
        }

        if (target) {
            const float yaw = simulation.aim() ? simulation.aim()->yaw : live.yaw;
            const float pitch = simulation.aim() ? simulation.aim()->pitch : live.pitch;
            const int ticks =
                simulate_placement_tick(world, settings, simulated, *target, body, tick_graph.keys, yaw, pitch);
            if (simulated.hit_vector) {
                simulation.set_aim(build_aim(settings, body, *simulated.hit_vector, target->hit_point,
                                             simulation.aim(), ticks),
                                   settings.silent_aim);
            }
        }
        simulation.update_rotation();
        if (forcing_counter_motion && !taking_knockback) {
            simulation.finish();
        }
        simulated.positions.push_back(simulation.position());
        const double feet = body.box().low[1];
        if (body.y <= kWorldBottom) {
            simulated.fail("Player would be below the world");
        } else if ((body.y < simulated.target.y - 1 && body.y < simulated.start.y - 1) ||
                   (path.target.y > feet && path.start.y > feet)) {
            simulated.fail(landed && !body.on_ground ? "Player would fall off after landing"
                                                     : "Player would be too low to land");
        } else if (target || simulated.placement || !finished) {
            continue;
        }
        break;
    }
    for (const Pos& pos : assumed) {
        world.forget(pos);
    }
    if (landed && (body.on_ground || finished)) {
        path.positions = simulated.positions;
        return path;
    }
    const int remaining = simulated.placement ? static_cast<int>(simulated.placement->pending.size()) : -1;
    if (simulated.failed()) {
        path.failure = simulated.failure;
        return path;
    }
    if (remaining > 0) {
        path.failure = simulated.failure;
        return path;
    }
    return std::nullopt;
}

}
