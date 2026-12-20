#pragma once

#include "modules/misc/blockIn/Placement.hpp"
#include "modules/misc/clutch/Simulation.hpp"

#include <chrono>
#include <deque>
#include <functional>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace bigtittes::engine::logic::clutch {

using block_in::PosHash;
using block_in::PosSet;

// block_in's click plus the flag that picks the ladder slot instead of a block
struct Target : block_in::Target {
    bool ladder = false;
};

// the block the player lands on (target), the block the clicks start from (start)
// and the clicks in between
struct Path {
    struct Placement {
        int facing = block_in::kNoFacing;
        std::deque<Target> pending;
        PosSet positions;
        int expected = 0;

        Placement(int facing, std::deque<Target> targets);
        void add(const std::deque<Target>& targets);
        [[nodiscard]] bool contains(const Pos& pos) const {
            return positions.contains(pos);
        }
    };

    Pos start;
    Pos target;
    std::vector<Vec> positions;
    std::optional<std::string> failure;
    int tick_limit = 0;
    std::optional<Vec> hit_vector;
    std::optional<Placement> placement;

    [[nodiscard]] int pending_count() const {
        return placement ? static_cast<int>(placement->pending.size()) : 0;
    }
    [[nodiscard]] int expected_count() const {
        return placement ? placement->expected : 0;
    }
    [[nodiscard]] bool failed() const {
        return failure.has_value();
    }
    void fail(const std::string& reason);
};

struct Settings {
    bool on_void = true;
    bool on_lethal_fall = true;
    bool on_more_than = false;
    double blocks = 6.0;
    double speed = 3.5;
    bool silent_aim = false;
    bool limit_blocks = false;
    int max_blocks = 5;
};

// what the live player is doing this tick, beyond its body
struct Status {
    float health = 20.0F;
    bool in_liquid = false;
    bool on_ladder = false;
    bool jump_held = false;
    // still on the ground but this tick's motion carries the box off its last support
    bool leaving_edge = false;
};

// strafe keys rewritten so the held direction still walks along the clutch yaw
struct Strafe {
    Keys original;
    Keys corrected;
};

// the bottom of the overworld on bedrock
inline constexpr int kWorldBottom = -64;
// the survival reach the ladder search places within (GameMode::getPickRange, 5.6 on bedrock)
inline constexpr double kReach = 5.6;

// what the clutch keeps between ticks to plan with, and the planning itself. the engine owns the input, the slots
// and the rotation on screen
class Planner {
public:
    using Clock = std::chrono::steady_clock;

    float place_yaw = 0.0F;
    float original_yaw = 0.0F;
    bool counter_motion = false;
    bool forcing_counter_motion = false;
    bool taking_knockback = false;
    int knockback_ticks = 0;
    double fall_target_y = -999.0;
    bool staircase_queued = false;
    bool recently_clutched = false;
    double saved_yaw = -999.0;
    double saved_pitch = -999.0;
    // the physical keys this tick, rewritten while counter motion is forced
    Keys graph;
    // the live rotation controller, null while nothing is aimed
    std::optional<Aim> aim;
    PosSet rejected;
    PosSet placeable;
    std::unordered_map<Pos, PosSet, PosHash> graph_map;

    // blocks the server took back, skipped for five seconds
    void reject_placement(const Pos& pos);
    [[nodiscard]] bool placement_rejected(const Pos& pos);

    [[nodiscard]] bool fall_triggered(World& world, const Settings& settings, const Body& live, const Status& status);
    [[nodiscard]] std::optional<Pos> landing_block(World& world, const Settings& settings, int max_ticks,
                                                   const Body& live, std::vector<Vec>* positions);
    [[nodiscard]] std::optional<Path> compute_path(World& world, const Settings& settings, const Body& live);
    // the first pending click whose block is still free, failing the path when its support went or an entity
    // stands in it
    [[nodiscard]] std::optional<Target> resolve_target(Path& path, World& world, bool simulated);
    // ticks until the target can be clicked from where the player is heading; writes the target's hit point and
    // the eye it is seen from into the path
    int simulate_placement_tick(World& world, const Settings& settings, Path& path, Target& target, const Body& body,
                                const Keys& keys, float yaw, float pitch);
    // aims at `target` from `eye`, fast enough to arrive within `ticks`
    [[nodiscard]] Aim build_aim(const Settings& settings, const Body& body, const Vec& eye, const Vec& target,
                                const std::optional<Aim>& existing, int ticks) const;
    // false when standing still on the target, true when the player would walk off it again
    [[nodiscard]] bool leaves_target(World& world, const Body& body, const Keys& keys, const Path& path) const;
    [[nodiscard]] std::optional<Strafe> strafe_state(float view_yaw, float target_yaw, bool forward, bool back,
                                                     bool left, bool right) const;
    // the clicks that build from the path's start block to its landing block
    void plan_placement_search(Path& path, World& world, const std::vector<Vec>& positions);

private:
    std::optional<Path> search(World& world, const Settings& settings, const Body& live);
    std::optional<Path> simulate_path(World& world, const Settings& settings, int max_ticks, Path& path,
                                      const Body& live);
    [[nodiscard]] int score_placement_path(const std::vector<Vec>& positions, const std::vector<Target>& path) const;
    [[nodiscard]] double sort_cost(const Vec& player, const Path& path) const;
    [[nodiscard]] bool can_place_on_target(World& world, const Target& target, const Simulation& simulation) const;

    std::vector<std::pair<Pos, Clock::time_point>> rejected_placements_;
};

// clicks stepping one axis at a time from `start` to `destination` through replaceable
// blocks, the lowest `score` kept
[[nodiscard]] std::optional<std::vector<Target>> search_path(World& world, const Pos& start, const Pos& destination,
                                                             int max_depth,
                                                             std::function<int(const std::vector<Target>&)> score);

// placement geometry the clutch uses
[[nodiscard]] bool face_visible(const Vec& eye, const Pos& block, int facing);
[[nodiscard]] std::optional<Vec> closest_hit_point(World& world, const Vec& eye, const Target& target, float yaw,
                                                   float pitch, double maximum_distance);
// where a ray along yaw/pitch lands within `reach`
[[nodiscard]] block_in::Hit trace(World& world, const Vec& eye, float yaw, float pitch, double reach);
// the ray hits the target's support face, or a block whose face places into the target's block
[[nodiscard]] bool hit_places(const block_in::Hit& hit, const Target& target);
[[nodiscard]] Vec closest_point(const Pos& block, const Vec& point);

}
