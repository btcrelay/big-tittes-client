#include "modules/misc/clutch/Ladder.hpp"

#include "engine/math/Angle.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <map>
#include <vector>

namespace bigtittes::engine::logic::clutch {
namespace {

constexpr double kSideEntryDepth = 0.28;
constexpr double kCatchCellInset = 0.02;
constexpr double kSupportClearance = 0.04;
constexpr double kCatchCandidateRadius = 0.67;
constexpr double kLadderTopClearance = 0.002;
constexpr int kMaxSimulationTicks = 20;
constexpr int kMaxExtensionBlocks = 6;
constexpr int kMaxReachableSupports = 12;
// bedrock's ladder is the modern 3/16 thick one
constexpr double kLadderThickness = 0.1875;
constexpr double kAirDecay = 0.91;
constexpr double kGroundDecay = 0.546;
constexpr double kCenteringDeadzone = 0.03;
constexpr double kAxisPressThreshold = 0.5;
// horizontal facings: south, west, north, east
constexpr int kHorizontals[4]{3, 4, 2, 5};
constexpr int kDirection[6][2]{{0, 0}, {0, 0}, {0, -1}, {0, 1}, {-1, 0}, {1, 0}};

int floor_of(double value) {
    return static_cast<int>(std::floor(value));
}

double lerp(double start, double end, double progress) {
    return start + (end - start) * progress;
}

struct Point {
    int tick = 0;
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double eye_y = 0.0;
    double motion_y = 0.0;
    float yaw = 0.0F;
    float pitch = 0.0F;
    Box box;
    bool on_ground = false;
    std::optional<Snapshot> snapshot;

    static Point capture(int tick, const Simulation& simulation) {
        const Body& body = simulation.body();
        return {tick,      body.x,     body.y,         body.z,         body.y + body.eye_height,
                body.motion[1], body.yaw, body.pitch, body.box(), body.on_ground, simulation.snapshot()};
    }

    static Point interpolate(const Point& start, const Point& end, double target_y) {
        const double vertical = end.y - start.y;
        double progress = std::abs(vertical) < 1.0e-9 ? 0.0 : (target_y - start.y) / vertical;
        progress = std::clamp(progress, 0.0, 1.0);
        Point point;
        point.tick = end.tick;
        point.x = lerp(start.x, end.x, progress);
        point.y = target_y;
        point.z = lerp(start.z, end.z, progress);
        point.eye_y = lerp(start.eye_y, end.eye_y, progress);
        point.motion_y = lerp(start.motion_y, end.motion_y, progress);
        point.yaw = start.yaw + wrap_degrees(end.yaw - start.yaw) * static_cast<float>(progress);
        point.pitch = static_cast<float>(lerp(start.pitch, end.pitch, progress));
        for (int axis = 0; axis < 3; ++axis) {
            point.box.low[axis] = lerp(start.box.low[axis], end.box.low[axis], progress);
            point.box.high[axis] = lerp(start.box.high[axis], end.box.high[axis], progress);
        }
        point.on_ground = false;
        point.snapshot = end.snapshot;
        return point;
    }

    [[nodiscard]] Vec eye() const {
        return {x, eye_y, z};
    }

    [[nodiscard]] bool intersects(const Pos& block, double margin = 0.0) const {
        return box.high[0] + margin > block.x && box.low[0] - margin < block.x + 1.0 && box.high[1] > block.y &&
            box.low[1] < block.y + 1.0 && box.high[2] + margin > block.z && box.low[2] - margin < block.z + 1.0;
    }

    [[nodiscard]] bool horizontally_intersects(const Pos& block, double margin) const {
        return box.high[0] + margin > block.x && box.low[0] - margin < block.x + 1.0 && box.high[2] + margin > block.z &&
            box.low[2] - margin < block.z + 1.0;
    }

    [[nodiscard]] bool horizontally_intersects(const Box& bounds, double margin) const {
        return box.high[0] + margin > bounds.low[0] && box.low[0] - margin < bounds.high[0] &&
            box.high[2] + margin > bounds.low[2] && box.low[2] - margin < bounds.high[2];
    }

    [[nodiscard]] bool swept_intersects(const Point& next, const Pos& block, double margin) const {
        const auto entry = [](double start, double end, double minimum, double maximum) {
            const double delta = end - start;
            if (std::abs(delta) < 1.0e-9) {
                return start >= minimum && start <= maximum ? -std::numeric_limits<double>::infinity()
                                                            : std::numeric_limits<double>::infinity();
            }
            return std::min((minimum - start) / delta, (maximum - start) / delta);
        };
        const auto exit = [](double start, double end, double minimum, double maximum) {
            const double delta = end - start;
            if (std::abs(delta) < 1.0e-9) {
                return start >= minimum && start <= maximum ? std::numeric_limits<double>::infinity()
                                                            : -std::numeric_limits<double>::infinity();
            }
            return std::max((minimum - start) / delta, (maximum - start) / delta);
        };
        double start[3];
        double end[3];
        double half[3];
        for (int axis = 0; axis < 3; ++axis) {
            start[axis] = (box.low[axis] + box.high[axis]) / 2.0;
            end[axis] = (next.box.low[axis] + next.box.high[axis]) / 2.0;
            half[axis] = (box.high[axis] - box.low[axis]) / 2.0 + (axis == 1 ? 0.0 : margin);
        }
        const double corner[3]{static_cast<double>(block.x), static_cast<double>(block.y),
                               static_cast<double>(block.z)};
        double entered = 0.0;
        double left = 1.0;
        for (int axis = 0; axis < 3; ++axis) {
            const double minimum = corner[axis] - half[axis];
            const double maximum = corner[axis] + 1.0 + half[axis];
            entered = std::max(entered, entry(start[axis], end[axis], minimum, maximum));
            left = std::min(left, exit(start[axis], end[axis], minimum, maximum));
        }
        return entered <= left;
    }
};

struct CatchSample {
    Point point;
    int latest_placement_tick = 0;
    int ladder_y = 0;
};

Box ladder_bounds(const Pos& ladder, int facing) {
    const int direction_x = kDirection[facing][0];
    const int direction_z = kDirection[facing][1];
    Box bounds{{static_cast<double>(ladder.x), static_cast<double>(ladder.y), static_cast<double>(ladder.z)},
               {ladder.x + 1.0, ladder.y + 1.0, ladder.z + 1.0}};
    if (direction_x > 0) {
        bounds.high[0] = bounds.low[0] + kLadderThickness;
    } else if (direction_x < 0) {
        bounds.low[0] = bounds.high[0] - kLadderThickness;
    } else if (direction_z > 0) {
        bounds.high[2] = bounds.low[2] + kLadderThickness;
    } else if (direction_z < 0) {
        bounds.low[2] = bounds.high[2] - kLadderThickness;
    }
    return bounds;
}

class LadderPlanner {
public:
    LadderPlanner(Planner& planner, World& world, const Body& live, const Keys& physical)
        : planner_(planner), world_(world), live_(live), physical_(physical) {
    }

    std::optional<LadderPlan> find(std::string& failure) {
        const std::vector<Point> trajectory = simulate_trajectory();
        if (trajectory.size() < 2) {
            failure = "Not enough time for a ladder rescue";
            return std::nullopt;
        }
        const std::vector<CatchSample> samples = catch_samples(trajectory);
        if (samples.empty()) {
            failure = "No ladder catch window in the fall trajectory";
            return std::nullopt;
        }
        std::vector<LadderPlan> plans;
        for (const CatchSample& sample : samples) {
            const int base_x = floor_of(sample.point.x);
            const int base_z = floor_of(sample.point.z);
            for (int x_offset = -1; x_offset <= 1; ++x_offset) {
                for (int z_offset = -1; z_offset <= 1; ++z_offset) {
                    const Pos ladder{base_x + x_offset, sample.ladder_y, base_z + z_offset};
                    for (const int facing : kHorizontals) {
                        const double catch_x = ladder.x + 0.5;
                        const double catch_z = ladder.z + 0.5;
                        const double error = std::hypot(catch_x - sample.point.x, catch_z - sample.point.z);
                        if (error > kCatchCandidateRadius) {
                            continue;
                        }
                        if (auto plan = build_plan(sample, ladder, facing, catch_x, catch_z, error, trajectory)) {
                            plans.push_back(std::move(*plan));
                        }
                    }
                }
            }
        }
        if (plans.empty()) {
            failure = "Could not place a ladder in time";
            return std::nullopt;
        }
        std::stable_sort(plans.begin(), plans.end(), [](const LadderPlan& first, const LadderPlan& second) {
            return first.score < second.score;
        });
        return std::move(plans.front());
    }

private:
    void apply_physical(Simulation& simulation) const {
        simulation.set_input(physical_.forward, physical_.back, physical_.left, physical_.right, false, false);
    }

    std::vector<Point> simulate_trajectory() {
        Simulation simulation(world_, live_, planner_.graph);
        apply_physical(simulation);
        std::vector<Point> points;
        for (int tick = 0; tick <= kMaxSimulationTicks; ++tick) {
            const bool on_ground = simulation.body().on_ground;
            points.push_back(Point::capture(tick, simulation));
            if (tick > 0 && on_ground) {
                break;
            }
            if (simulation.body().y <= kWorldBottom) {
                break;
            }
            simulation.tick();
            if (tick == 0) {
                apply_physical(simulation);
            }
        }
        return points;
    }

    std::vector<CatchSample> catch_samples(const std::vector<Point>& trajectory) const {
        // keyed like the original (ladder y, tick), kept in insertion order
        std::vector<std::pair<std::int64_t, CatchSample>> samples;
        const auto add = [&](const CatchSample& sample, bool prefer) {
            const std::int64_t key = (static_cast<std::int64_t>(sample.ladder_y) << 32) |
                (static_cast<std::int64_t>(sample.point.tick) & 0xFFFFFFFFLL);
            for (auto& [existing_key, existing] : samples) {
                if (existing_key == key) {
                    if (prefer) {
                        existing = sample;
                    }
                    return;
                }
            }
            samples.emplace_back(key, sample);
        };
        const Point& last = trajectory.back();
        const int minimum_ladder_y = last.on_ground ? floor_of(last.y + 1.0e-4) : kWorldBottom;
        const Point& initial = trajectory.front();
        const int initial_ladder_y = floor_of(initial.y + 1.0e-4);
        const double initial_entry_y = initial_ladder_y + 1.0 - kSideEntryDepth;
        if (!initial.on_ground && initial.motion_y < 0.0 && initial_ladder_y >= minimum_ladder_y &&
            initial.y <= initial_entry_y + 1.0e-4) {
            add({initial, initial.tick, initial_ladder_y}, false);
        }
        for (std::size_t index = 1; index < trajectory.size(); ++index) {
            const Point& previous = trajectory[index - 1];
            const Point& current = trajectory[index];
            if (current.y >= previous.y || (previous.motion_y >= 0.0 && current.motion_y >= 0.0)) {
                continue;
            }
            const int highest = floor_of(previous.y - 1.0 + kSideEntryDepth + 1.0e-4);
            const int lowest = std::max(minimum_ladder_y, floor_of(current.y - 1.0 + kSideEntryDepth + 1.0e-4) + 1);
            for (int ladder_y = highest; ladder_y >= lowest; --ladder_y) {
                const double side_entry = ladder_y + 1.0 - kSideEntryDepth;
                if (previous.y < side_entry || current.y >= side_entry) {
                    continue;
                }
                add({Point::interpolate(previous, current, side_entry), previous.tick, ladder_y}, true);
            }
            const int ladder_y = floor_of(current.y + 1.0e-4);
            const double side_entry = ladder_y + 1.0 - kSideEntryDepth;
            if (!current.on_ground && current.motion_y < 0.0 && ladder_y >= minimum_ladder_y && current.y >= ladder_y &&
                current.y <= side_entry + 1.0e-4) {
                add({current, current.tick, ladder_y}, false);
            }
        }
        std::vector<CatchSample> out;
        out.reserve(samples.size());
        for (auto& [key, sample] : samples) {
            out.push_back(sample);
        }
        return out;
    }

    bool stable_support(const Pos& block) {
        return world_.solid(block) && !world_.empty(block) && !world_.interactive(block);
    }

    std::optional<LadderPlan> build_plan(const CatchSample& sample, const Pos& ladder, int facing, double catch_x,
                                         double catch_z, double movement_error, const std::vector<Point>& trajectory) {
        if (!world_.replaceable(ladder)) {
            return std::nullopt;
        }
        const Pos support = ladder.offset(block_in::opposite(facing));
        std::deque<Target> targets;
        Target ladder_target;
        ladder_target.support = support;
        ladder_target.facing = facing;
        ladder_target.ladder = true;
        if (!stable_support(support)) {
            if (!world_.replaceable(support)) {
                return std::nullopt;
            }
            const auto extension = extension_path(support, trajectory, sample.latest_placement_tick);
            if (!extension || extension->empty()) {
                return std::nullopt;
            }
            targets.insert(targets.end(), extension->begin(), extension->end());
        }
        targets.push_back(ladder_target);
        int tick_cursor = 0;
        double rotation_total = 0.0;
        int ladder_tick = -1;
        for (const Target& target : targets) {
            const auto opportunity =
                placement_opportunity(target, trajectory, tick_cursor, sample.latest_placement_tick, !target.ladder);
            if (!opportunity) {
                return std::nullopt;
            }
            tick_cursor = opportunity->first + 1;
            rotation_total += opportunity->second;
            ladder_tick = opportunity->first;
        }
        const auto caught = controlled_catch(trajectory, ladder_tick, ladder, support);
        if (!caught) {
            return std::nullopt;
        }
        const int slack = caught->first - ladder_tick;
        const double score = movement_error * 1000.0 + caught->second * 250.0 + rotation_total * 2.0 +
            caught->first * 4.0 - slack * 30.0 + static_cast<double>(targets.size()) * 5.0;
        LadderPlan plan;
        plan.ladder = ladder;
        plan.facing = facing;
        plan.catch_x = catch_x;
        plan.catch_z = catch_z;
        plan.catch_tick = caught->first;
        plan.score = score;
        plan.path.start = {ladder.x, ladder.y - 1, ladder.z};
        plan.path.target = ladder;
        plan.path.placement.emplace(facing, std::move(targets));
        return plan;
    }

    std::optional<std::vector<Target>> extension_path(const Pos& anchor, const std::vector<Point>& trajectory,
                                                      int latest_placement_tick) {
        const int max_depth = std::min(std::max(0, latest_placement_tick - 2), kMaxExtensionBlocks);
        if (max_depth == 0) {
            return std::nullopt;
        }
        std::optional<std::vector<Target>> best;
        double best_score = std::numeric_limits<double>::max();
        for (const Pos& start : reachable_supports(trajectory)) {
            const auto path = search_path(world_, start, anchor, max_depth, [](const std::vector<Target>& candidate) {
                return static_cast<int>(candidate.size());
            });
            if (!path || path->empty() || static_cast<int>(path->size()) > max_depth || !(path->back().placed() == anchor)) {
                continue;
            }
            const double score = path->size() * 100.0 + std::abs(start.y - anchor.y) * 3.0;
            if (score < best_score) {
                best_score = score;
                best = path;
            }
        }
        return best;
    }

    std::vector<Pos> reachable_supports(const std::vector<Point>& trajectory) {
        const Point& start = trajectory.front();
        const int player_x = floor_of(start.x);
        const int player_y = floor_of(start.y);
        const int player_z = floor_of(start.z);
        std::vector<Pos> candidates;
        for (int y_offset = -1; y_offset <= 3; ++y_offset) {
            for (int x_offset = -4; x_offset <= 4; ++x_offset) {
                for (int z_offset = -4; z_offset <= 4; ++z_offset) {
                    const Pos block{player_x + x_offset, player_y + y_offset, player_z + z_offset};
                    if (!stable_support(block) || planner_.placement_rejected(block)) {
                        continue;
                    }
                    candidates.push_back(block);
                }
            }
        }
        std::stable_sort(candidates.begin(), candidates.end(), [&](const Pos& first, const Pos& second) {
            return std::hypot(first.x + 0.5 - start.x, first.z + 0.5 - start.z) <
                std::hypot(second.x + 0.5 - start.x, second.z + 0.5 - start.z);
        });
        if (candidates.size() > static_cast<std::size_t>(kMaxReachableSupports)) {
            candidates.resize(kMaxReachableSupports);
        }
        return candidates;
    }

    // {tick, rotation distance} of the earliest point the click can be made from
    std::optional<std::pair<int, double>> placement_opportunity(const Target& target, const std::vector<Point>& trajectory,
                                                                int earliest, int latest, bool solid_block) {
        if (latest < earliest) {
            return std::nullopt;
        }
        std::optional<std::pair<int, double>> best;
        for (const Point& point : trajectory) {
            if (point.tick < earliest) {
                continue;
            }
            if (point.tick > latest) {
                break;
            }
            const Pos placed = target.placed();
            if (solid_block && (point.intersects(placed) || !world_.space_clear(placed))) {
                continue;
            }
            const Vec eye = point.eye();
            if (!face_visible(eye, target.support, target.facing)) {
                continue;
            }
            const auto hit = closest_hit_point(world_, eye, target, point.yaw, point.pitch, kReach);
            if (!hit) {
                continue;
            }
            float yaw = 0.0F;
            float pitch = 0.0F;
            rotation_to(eye, *hit, point.yaw, yaw, pitch);
            const double turn = std::abs(wrap_degrees(yaw - point.yaw)) + std::abs(pitch - point.pitch);
            if (!best || point.tick < best->first || (point.tick == best->first && turn < best->second)) {
                best = std::pair{point.tick, turn};
            }
        }
        return best;
    }

    static bool vertically_overlaps(const Point& point, const Pos& ladder) {
        return point.box.high[1] > ladder.y && point.box.low[1] < ladder.y + 1.0;
    }

    static double center_error(const Point& point, const Pos& ladder) {
        return std::hypot(point.x - (ladder.x + 0.5), point.z - (ladder.z + 0.5));
    }

    static bool safe_catch(const Point& point, const Pos& ladder, const Pos& support) {
        const bool inside = point.x >= ladder.x + kCatchCellInset && point.x <= ladder.x + 1.0 - kCatchCellInset &&
            point.z >= ladder.z + kCatchCellInset && point.z <= ladder.z + 1.0 - kCatchCellInset;
        return inside && !point.horizontally_intersects(support, kSupportClearance);
    }

    static int facing_from_support(const Pos& ladder, const Pos& support) {
        const int dx = ladder.x - support.x;
        const int dz = ladder.z - support.z;
        for (const int facing : kHorizontals) {
            if (kDirection[facing][0] == dx && kDirection[facing][1] == dz) {
                return facing;
            }
        }
        return kHorizontals[0];
    }

    // {catch tick, centre error left} when steering from the ladder's placement lands the body in its cell
    std::optional<std::pair<int, double>> controlled_catch(const std::vector<Point>& trajectory, int start_tick,
                                                           const Pos& ladder, const Pos& support) {
        const Point* start = nullptr;
        for (const Point& point : trajectory) {
            if (point.tick == start_tick) {
                start = &point;
                break;
            }
        }
        if (start == nullptr || !start->snapshot) {
            return std::nullopt;
        }
        Simulation simulation(world_, start->snapshot->body, start->snapshot->keys);
        Point previous = Point::capture(start_tick, simulation);
        if (safe_catch(previous, ladder, support) && vertically_overlaps(previous, ladder)) {
            return std::pair{start_tick, center_error(previous, ladder)};
        }
        const Box bounds = ladder_bounds(ladder, facing_from_support(ladder, support));
        const int last_tick = std::min(kMaxSimulationTicks, start_tick + kMaxSimulationTicks);
        for (int tick = start_tick + 1; tick <= last_tick; ++tick) {
            const Keys input = centering(simulation.body(), ladder.x + 0.5, ladder.z + 0.5);
            simulation.set_input(input.forward, input.back, input.left, input.right, false, false);
            simulation.tick(false);
            const Point current = Point::capture(tick, simulation);
            if (current.intersects(support, kSupportClearance) ||
                previous.swept_intersects(current, support, kSupportClearance)) {
                return std::nullopt;
            }
            const double ladder_top = ladder.y + 1.0;
            if (previous.y >= ladder_top && current.y < ladder_top &&
                Point::interpolate(previous, current, ladder_top).horizontally_intersects(bounds, kLadderTopClearance)) {
                return std::nullopt;
            }
            if (current.on_ground) {
                return std::nullopt;
            }
            if (safe_catch(current, ladder, support) && vertically_overlaps(current, ladder)) {
                return std::pair{tick, center_error(current, ladder)};
            }
            if (current.y < ladder.y - 0.05 || current.motion_y >= 0.0) {
                return std::nullopt;
            }
            previous = current;
        }
        return std::nullopt;
    }

    Planner& planner_;
    World& world_;
    const Body& live_;
    Keys physical_;
};

}

Keys centering(const Body& body, double center_x, double center_z) {
    double residual_x = center_x - body.x;
    double residual_z = center_z - body.z;
    const double decay = body.on_ground ? kGroundDecay : kAirDecay;
    const double drift = decay * (1.0 + decay);
    residual_x -= body.motion[0] * drift;
    residual_z -= body.motion[2] * drift;
    const double magnitude = std::sqrt(residual_x * residual_x + residual_z * residual_z);
    if (magnitude < kCenteringDeadzone) {
        return {};
    }
    const double unit_x = residual_x / magnitude;
    const double unit_z = residual_z / magnitude;
    const float yaw = body.yaw * static_cast<float>(kRadiansPerDegree);
    const float sin_yaw = std::sin(yaw);
    const float cos_yaw = std::cos(yaw);
    const double forward = unit_x * -sin_yaw + unit_z * cos_yaw;
    const double right = unit_x * -cos_yaw + unit_z * -sin_yaw;
    Keys keys;
    keys.forward = forward > kAxisPressThreshold;
    keys.back = forward < -kAxisPressThreshold;
    keys.left = right < -kAxisPressThreshold;
    keys.right = right > kAxisPressThreshold;
    return keys;
}

std::optional<LadderPlan> find_ladder_plan(Planner& planner, World& world, const Body& live, const Keys& physical,
                                           std::string& failure) {
    failure.clear();
    LadderPlanner ladder(planner, world, live, physical);
    return ladder.find(failure);
}

}
