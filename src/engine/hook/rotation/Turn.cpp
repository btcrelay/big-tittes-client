#include "engine/hook/rotation/Turn.hpp"

#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/math/Angle.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>

namespace bigtittes::engine::hook::rotation {
namespace {

// one mouse count at the reference sensitivity (0.5): mouse scale 1, 0.15 degrees, one update a millisecond
constexpr double kDegreesPerCount = 0.15;
constexpr double kUpdatesPerMs = 1.0;
// a long stall doesn't snap the whole turn in one frame
constexpr double kMaxFrameMs = 100.0;
using sdk::actor::kEyeHeight;
constexpr double kRadians = logic::kDegreesPerRadian;

double accelerate(Acceleration acceleration, double step, double left, bool pitch) {
    switch (acceleration) {
    case Acceleration::angle_based:
        return pitch ? step * (135.0 + left) / 90.0 : step * (225.0 + left) / 180.0;
    case Acceleration::linear:
        return step + left * 0.05;
    case Acceleration::cubic: {
        const double shifted = left / (pitch ? 75.0 : 100.0) + 0.7;
        const double multiplier = 0.4 + 2.0 * std::pow(shifted, 3.0) + std::pow(shifted, 2.0);
        return step * (pitch ? std::max(1.0, multiplier) : std::clamp(multiplier, 1.0, 4.0));
    }
    case Acceleration::none:
        break;
    }
    return step;
}

bool outside_tolerance(const Turn& turn, double left) {
    return std::lround(left / kDegreesPerCount) > std::max(std::lround(turn.tolerance / kDegreesPerCount), 0L);
}

float add_pending_step(const Turn& turn, float pending, double error, double step) {
    if (turn.clamp_to_remaining) {
        step = std::min(step, std::abs(error / kDegreesPerCount));
    }
    return static_cast<float>(error > 0.0 ? pending + step : pending - step);
}

void aim_at_point(Turn& turn, const sdk::actor::View& view) {
    const double dx = turn.point[0] - view.x;
    const double dy = turn.point[1] - (view.y + kEyeHeight);
    const double dz = turn.point[2] - view.z;
    turn.target_yaw = static_cast<float>(std::atan2(-dx, dz) * kRadians);
    turn.target_pitch =
        turn.has_fixed_pitch ? turn.fixed_pitch : static_cast<float>(-std::atan2(dy, std::hypot(dx, dz)) * kRadians);
}

// one controller update: queue counts toward the target, judged from where the look lands once the queue is applied
void update(Turn& turn, float yaw, float pitch) {
    const float predicted_yaw = yaw + static_cast<float>(static_cast<int>(turn.pending_yaw)) * kDegreesPerCount;
    const float predicted_pitch = pitch + static_cast<float>(static_cast<int>(turn.pending_pitch)) * kDegreesPerCount;
    const double yaw_error = logic::wrap_degrees(std::fmod(turn.target_yaw - predicted_yaw, 360.0F));
    const double pitch_error = logic::wrap_degrees(std::fmod(turn.target_pitch - predicted_pitch, 360.0F));
    bool yaw_done = true;
    if (turn.has_yaw && outside_tolerance(turn, std::abs(yaw_error))) {
        double step = turn.speed * 0.25;
        const double ratio = std::abs(yaw_error) / std::abs(pitch_error);
        if (turn.scale_axes && ratio < 1.0) {
            step *= ratio;
        }
        turn.pending_yaw = add_pending_step(turn, turn.pending_yaw, yaw_error,
                                            accelerate(turn.acceleration, step, std::abs(yaw_error), false));
        yaw_done = false;
    }
    bool pitch_done = true;
    if (outside_tolerance(turn, std::abs(pitch_error))) {
        double step = turn.speed * 0.25;
        const double ratio = std::abs(pitch_error) / std::abs(yaw_error);
        if (turn.scale_axes && ratio < 1.0) {
            step *= ratio;
        }
        turn.pending_pitch = add_pending_step(turn, turn.pending_pitch, pitch_error,
                                              accelerate(turn.acceleration, step, std::abs(pitch_error), true));
        pitch_done = false;
    }
    turn.complete = yaw_done && pitch_done && std::abs(turn.pending_yaw) < 1.0F && std::abs(turn.pending_pitch) < 1.0F;
}

void update_jitter(Turn& turn) {
    ++turn.jitter_ticks;
    if (turn.jitter_ticks >= 250 + std::uniform_int_distribution<int>(0, 49)(turn.random)) {
        turn.jitter_ticks = std::uniform_int_distribution<int>(-100, -51)(turn.random);
        turn.yaw_jitter_direction = std::uniform_int_distribution<int>(-1, 1)(turn.random);
        turn.pitch_jitter_direction = -std::uniform_int_distribution<int>(-1, 1)(turn.random);
    }
    int yaw_step = turn.yaw_jitter_direction;
    int pitch_step = turn.pitch_jitter_direction;
    if (std::uniform_int_distribution<int>(0, 9)(turn.random) < 2) {
        yaw_step = 0;
    }
    if (std::uniform_int_distribution<int>(0, 9)(turn.random) < 2) {
        pitch_step = 0;
    }
    if (turn.jitter_ticks < 0) {
        yaw_step = 0;
        pitch_step = 0;
    }
    if (std::uniform_int_distribution<int>(0, 19)(turn.random) == 1) {
        turn.yaw_jitter += yaw_step;
        turn.pitch_jitter += pitch_step;
    }
    if ((turn.pending_yaw > 0.0F && turn.yaw_jitter < 0) || (turn.pending_yaw < 0.0F && turn.yaw_jitter > 0)) {
        turn.yaw_jitter = 0;
    }
}

// the queued counts land as whole mouse counts, the fraction waits for the next update
void apply_pending(Turn& turn, float& yaw, float& pitch) {
    if (turn.randomize) {
        update_jitter(turn);
        turn.pending_yaw += static_cast<float>(turn.yaw_jitter);
        turn.pending_pitch += static_cast<float>(turn.pitch_jitter);
    }
    const int yaw_counts = static_cast<int>(turn.pending_yaw);
    const int pitch_counts = static_cast<int>(turn.pending_pitch);
    turn.pending_yaw -= static_cast<float>(yaw_counts);
    turn.pending_pitch -= static_cast<float>(pitch_counts);
    yaw += static_cast<float>(yaw_counts * kDegreesPerCount);
    pitch = std::clamp(pitch + static_cast<float>(pitch_counts * kDegreesPerCount), -90.0F, 90.0F);
    turn.yaw_jitter = 0;
    turn.pitch_jitter = 0;
}

}

Turn start(const sdk::actor::View& view, bool silent) {
    Turn turn;
    turn.silent = silent;
    turn.target_yaw = view.yaw;
    turn.target_pitch = view.pitch;
    turn.current_yaw = view.yaw;
    turn.current_pitch = view.pitch;
    turn.stepped_at = std::chrono::steady_clock::now();
    return turn;
}

void look(const Turn& turn, const sdk::actor::View& view, float& yaw, float& pitch) {
    yaw = turn.silent ? turn.current_yaw : view.yaw;
    pitch = turn.silent ? turn.current_pitch : view.pitch;
}

bool done(const Turn& turn, const sdk::actor::View&) {
    return turn.complete;
}

void step(Turn& turn, const sdk::actor::View& view, float* delta, const void* owner) {
    const auto now = std::chrono::steady_clock::now();
    const double elapsed =
        std::clamp(std::chrono::duration<double, std::milli>(now - turn.stepped_at).count(), 0.0, kMaxFrameMs);
    turn.stepped_at = now;
    turn.update_carry += elapsed * kUpdatesPerMs;
    const int updates = static_cast<int>(std::lround(turn.update_carry));
    turn.update_carry -= updates;
    float start_yaw = 0.0F;
    float start_pitch = 0.0F;
    look(turn, view, start_yaw, start_pitch);
    float yaw = start_yaw;
    float pitch = start_pitch;
    for (int index = 0; index < updates; ++index) {
        if (turn.has_point) {
            aim_at_point(turn, view);
        }
        update(turn, yaw, pitch);
        apply_pending(turn, yaw, pitch);
    }
    if (turn.silent) {
        turn.current_yaw = yaw;
        turn.current_pitch = pitch;
        (void)impl::silent_rotation::set(owner, turn.current_yaw, turn.current_pitch, true);
        return;
    }
    if (delta != nullptr) {
        // the turn delta runs opposite to pitch
        delta[1] += yaw - start_yaw;
        delta[0] -= pitch - start_pitch;
    }
}

}
