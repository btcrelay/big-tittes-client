#pragma once

#include "modules/misc/clutch/Planner.hpp"

#include <optional>
#include <string>

namespace bigtittes::engine::logic::clutch {

// the clicks that end with a ladder on the side of a block the fall sweeps past
struct LadderPlan {
    Path path;
    Pos ladder;
    int facing = block_in::kNoFacing;
    double catch_x = 0.0;
    double catch_z = 0.0;
    int catch_tick = 0;
    double score = 0.0;
};

// keys that steer the player over a block centre, the drift of the next two ticks taken off first. bedrock grabs a
// ladder as soon as the body is inside its cell, no wall contact needed
[[nodiscard]] Keys centering(const Body& body, double center_x, double center_z);

// searches the fall for a ladder cell the body sweeps through, anchored on a block that
// is already there or on a short chain built out from a reachable one, then checks the catch by steering into it
[[nodiscard]] std::optional<LadderPlan> find_ladder_plan(Planner& planner, World& world, const Body& live,
                                                         const Keys& physical, std::string& failure);

}
