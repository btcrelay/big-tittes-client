#pragma once

#include "engine/sdk/actor/View.hpp"

#include <chrono>
#include <random>

namespace bigtittes::engine::hook::rotation {

// how the step grows with the angle left: angle based scales the step by (225 + left) / 180 on yaw and
// (135 + left) / 90 on pitch, linear adds 5% of it, cubic multiplies it by a curve of what's left
enum class Acceleration { none, linear, angle_based, cubic };

// a turn driven like a mouse: about one update a millisecond, each adding speed * 0.25 counts (after acceleration) to
// a pending delta aimed at where the look will be once that delta lands, then moving whole counts of 0.15 degrees and
// keeping the fraction. a silent turn moves its own look and sends it to the server, a visible one moves the view
struct Turn {
    bool silent = false;
    // false leaves the yaw where it is and only turns the pitch
    bool has_yaw = true;
    float target_yaw = 0.0F;
    float target_pitch = 0.0F;
    // aim at a world point instead, re-aimed from the eye on every update
    bool has_point = false;
    double point[3]{};
    // with a point, keep this pitch and only take the yaw from it
    bool has_fixed_pitch = false;
    float fixed_pitch = 0.0F;
    float current_yaw = 0.0F;
    float current_pitch = 0.0F;
    float speed = 1.0F;
    float tolerance = 0.0F;
    bool scale_axes = false;
    bool clamp_to_remaining = false;
    Acceleration acceleration = Acceleration::none;
    // small wandering offsets on top of the movement, like a hand on the mouse
    bool randomize = false;
    bool complete = false;

    float pending_yaw = 0.0F;
    float pending_pitch = 0.0F;
    double update_carry = 0.0;
    int jitter_ticks = 0;
    int yaw_jitter_direction = 0;
    int pitch_jitter_direction = 0;
    int yaw_jitter = 0;
    int pitch_jitter = 0;
    std::mt19937 random{std::random_device{}()};
    std::chrono::steady_clock::time_point stepped_at{};
};

[[nodiscard]] Turn start(const sdk::actor::View& view, bool silent);
// where the turn looks now: its own look when silent, the view otherwise
void look(const Turn& turn, const sdk::actor::View& view, float& yaw, float& pitch);
// both axes inside the tolerance with nothing pending
[[nodiscard]] bool done(const Turn& turn, const sdk::actor::View& view);
// the frame's worth of updates; a silent turn holds the server's rotation under `owner`, a visible one adds to the
// turn delta
void step(Turn& turn, const sdk::actor::View& view, float* delta, const void* owner);

}
