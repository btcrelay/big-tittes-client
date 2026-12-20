#include "modules/misc/clutch/Simulation.hpp"

#include "engine/math/Angle.hpp"

#include <algorithm>
#include <cmath>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::logic::clutch {
namespace {

constexpr float kGravity = 0.08F;
constexpr float kDrag = 0.98F;
constexpr float kAirFriction = 0.91F;
constexpr float kDefaultFriction = 0.6F;
constexpr float kJump = 0.42F;
constexpr float kSprintJump = 0.2F;
constexpr float kClimbSpeed = 0.2F;
constexpr int kJumpDelay = 10;
constexpr double kStepHeight = 0.5625;

// the game's 65536 entry sine table, so a simulated tick rounds the same way the real one does
float table_sin(float radians) {
    static const auto table = [] {
        std::vector<float> values(65536);
        for (int i = 0; i < 65536; ++i) {
            values[i] = static_cast<float>(std::sin(static_cast<double>(i) * 3.141592653589793 * 2.0 / 65536.0));
        }
        return values;
    }();
    return table[static_cast<int>(radians * 10430.378F) & 65535];
}

float table_cos(float radians) {
    return table_sin(radians + 1.5707964F);
}

std::string_view bare(std::string_view name) {
    const auto colon = name.find(':');
    return colon == std::string_view::npos ? name : name.substr(colon + 1);
}

// the top of a block's collision inside its cube: slabs and carpets are the partial shapes a clutch lands on. the
// block state isn't read, so a slab counts as a bottom one
double block_height(std::string_view name) {
    name = bare(name);
    if (name.find("carpet") != std::string_view::npos) {
        return 0.0625;
    }
    if (name.find("slab") != std::string_view::npos && name.find("double") == std::string_view::npos) {
        return 0.5;
    }
    return 1.0;
}

double clip(double low, double high, double other_low, double other_high, double delta) {
    if (delta > 0.0 && other_high <= low) {
        return std::min(delta, low - other_high);
    }
    if (delta < 0.0 && other_low >= high) {
        return std::max(delta, high - other_low);
    }
    return delta;
}

bool overlaps(double low, double high, double other_low, double other_high) {
    return other_high > low && other_low < high;
}

}

bool Aim::complete() const {
    return std::abs(wrap_degrees(target_yaw - yaw)) < 1.0e-3F && std::abs(target_pitch - pitch) < 1.0e-3F;
}

void Aim::set_target(float new_yaw, float new_pitch) {
    target_yaw = new_yaw;
    target_pitch = std::clamp(new_pitch, -90.0F, 90.0F);
}

void Aim::step(float fraction) {
    const float yaw_left = wrap_degrees(target_yaw - yaw);
    const float pitch_left = target_pitch - pitch;
    const float total = std::abs(yaw_left) + std::abs(pitch_left);
    if (total < 1.0e-4F) {
        yaw = yaw + yaw_left;
        pitch = target_pitch;
        return;
    }
    const float maximum = std::max(speed, 0.0F) * kSpeedScale;
    float limit = maximum * fraction;
    // linear acceleration (the angle reset) ramps up over the first stretch instead of snapping to full speed
    if (linear) {
        limit *= std::clamp((travelled + 1.0F) / 10.0F, 0.1F, 1.0F);
    } else if (fraction < 1.0F && total < maximum) {
        // Ease the rendered tail of a turn while leaving the simulated whole-tick endpoint intact.
        limit = std::min(limit, std::max(0.10F, total * (1.0F - std::exp(-4.0F * fraction))));
    }
    const float scale = std::min(1.0F, limit / total);
    yaw += yaw_left * scale;
    pitch += pitch_left * scale;
    travelled += total * scale;
}

Simulation::Simulation(World& world, const Body& body, const Keys& snapshot)
    : world_(world), body_(body), snapshot_(snapshot), keys_(snapshot) {
}

void Simulation::set_forward_only() {
    snapshot_.forward = true;
    snapshot_.back = false;
    snapshot_.left = false;
    snapshot_.right = false;
    set_directional(true, false, false, false);
}

void Simulation::set_directional(bool forward, bool back, bool left, bool right) {
    keys_.forward = forward;
    keys_.back = back;
    keys_.left = left;
    keys_.right = right;
}

void Simulation::set_input(bool forward, bool back, bool left, bool right, bool jump, bool sneak) {
    keys_ = {forward, back, left, right, jump, sneak};
}

void Simulation::set_aim(std::optional<Aim> aim, bool silent) {
    aim_ = aim;
    silent_ = silent;
}

float Simulation::aim_yaw() const {
    return aim_ ? aim_->yaw : body_.yaw;
}

float Simulation::aim_pitch() const {
    return aim_ ? aim_->pitch : body_.pitch;
}

void Simulation::update_rotation() {
    if (!aim_) {
        return;
    }
    aim_->step();
    if (!silent_) {
        body_.yaw = aim_->yaw;
        body_.pitch = std::clamp(aim_->pitch, -90.0F, 90.0F);
    }
}

bool Simulation::climbable() {
    const Pos feet{static_cast<int>(std::floor(body_.x)), static_cast<int>(std::floor(body_.y)),
                   static_cast<int>(std::floor(body_.z))};
    const std::string& name = world_.name(feet);
    return name.find("ladder") != std::string::npos || name.find("vine") != std::string::npos;
}

// axis by axis like the game: y first, then x, then z, each clipped against every collision box on the way. a
// blocked horizontal move on the ground retries 0.5625 higher and keeps whichever goes further
void Simulation::move(double dx, double dy, double dz) {
    const double original[3]{dx, dy, dz};
    const Box start = body_.box();
    const int low_x = static_cast<int>(std::floor(std::min(start.low[0], start.low[0] + dx))) - 1;
    const int high_x = static_cast<int>(std::floor(std::max(start.high[0], start.high[0] + dx))) + 1;
    const int low_y = static_cast<int>(std::floor(std::min(start.low[1], start.low[1] + dy))) - 1;
    const int high_y = static_cast<int>(std::floor(std::max(start.high[1], start.high[1] + std::max(dy, kStepHeight)))) + 1;
    const int low_z = static_cast<int>(std::floor(std::min(start.low[2], start.low[2] + dz))) - 1;
    const int high_z = static_cast<int>(std::floor(std::max(start.high[2], start.high[2] + dz))) + 1;
    std::vector<Box> solids;
    for (int x = low_x; x <= high_x; ++x) {
        for (int y = low_y; y <= high_y; ++y) {
            for (int z = low_z; z <= high_z; ++z) {
                if (world_.solid({x, y, z})) {
                    const double top = block_height(world_.name({x, y, z}));
                    solids.push_back({{static_cast<double>(x), static_cast<double>(y), static_cast<double>(z)},
                                      {x + 1.0, y + top, z + 1.0}});
                }
            }
        }
    }
    const auto sweep = [&](Box box, double mx, double my, double mz, double out[3]) {
        for (const Box& s : solids) {
            if (overlaps(box.low[0], box.high[0], s.low[0], s.high[0]) && overlaps(box.low[2], box.high[2], s.low[2], s.high[2])) {
                my = clip(s.low[1], s.high[1], box.low[1], box.high[1], my);
            }
        }
        box.low[1] += my;
        box.high[1] += my;
        for (const Box& s : solids) {
            if (overlaps(box.low[1], box.high[1], s.low[1], s.high[1]) && overlaps(box.low[2], box.high[2], s.low[2], s.high[2])) {
                mx = clip(s.low[0], s.high[0], box.low[0], box.high[0], mx);
            }
        }
        box.low[0] += mx;
        box.high[0] += mx;
        for (const Box& s : solids) {
            if (overlaps(box.low[0], box.high[0], s.low[0], s.high[0]) && overlaps(box.low[1], box.high[1], s.low[1], s.high[1])) {
                mz = clip(s.low[2], s.high[2], box.low[2], box.high[2], mz);
            }
        }
        out[0] = mx;
        out[1] = my;
        out[2] = mz;
    };
    double moved[3];
    sweep(start, dx, dy, dz, moved);
    bool stepped_up = false;
    const bool blocked_sideways = moved[0] != dx || moved[2] != dz;
    const bool may_step = body_.on_ground || (moved[1] != dy && dy < 0.0);
    if (may_step && blocked_sideways) {
        // up by the step height, across, then back down onto whatever is there
        double up[3];
        sweep(start, 0.0, kStepHeight, 0.0, up);
        Box raised = start;
        raised.low[1] += up[1];
        raised.high[1] += up[1];
        double across[3];
        sweep(raised, dx, 0.0, dz, across);
        raised.low[0] += across[0];
        raised.high[0] += across[0];
        raised.low[2] += across[2];
        raised.high[2] += across[2];
        double down[3];
        sweep(raised, 0.0, -up[1] + std::min(dy, 0.0), 0.0, down);
        const double stepped[3]{across[0], up[1] + down[1], across[2]};
        if (stepped[0] * stepped[0] + stepped[2] * stepped[2] > moved[0] * moved[0] + moved[2] * moved[2]) {
            moved[0] = stepped[0];
            moved[1] = stepped[1];
            moved[2] = stepped[2];
            stepped_up = true;
        }
    }
    body_.x += moved[0];
    body_.y += moved[1];
    body_.z += moved[2];
    const bool vertical = stepped_up || moved[1] != original[1];
    body_.on_ground = stepped_up || (vertical && original[1] < 0.0);
    body_.collided_x = moved[0] != original[0];
    body_.collided_z = moved[2] != original[2];
    body_.collided_horizontally = body_.collided_x || body_.collided_z;
    if (body_.collided_x) {
        body_.motion[0] = 0.0;
    }
    if (vertical) {
        body_.motion[1] = 0.0;
    }
    if (body_.collided_z) {
        body_.motion[2] = 0.0;
    }
}

float Simulation::friction(const Pos& pos) {
    const std::string_view name = bare(world_.name(pos));
    if (name == "blue_ice") {
        return 0.989F;
    }
    if (name.find("ice") != std::string_view::npos) {
        return 0.98F;
    }
    if (name == "slime") {
        return 0.8F;
    }
    return kDefaultFriction;
}

void Simulation::tick(bool rotate) {
    if (rotate) {
        update_rotation();
    }
    Body& body = body_;
    float motion[3]{static_cast<float>(body.motion[0]), static_cast<float>(body.motion[1]),
                    static_cast<float>(body.motion[2])};
    float forward = (keys_.forward ? 1.0F : 0.0F) - (keys_.back ? 1.0F : 0.0F);
    float strafe = (keys_.left ? 1.0F : 0.0F) - (keys_.right ? 1.0F : 0.0F);
    if (keys_.sneak) {
        forward *= 0.3F;
        strafe *= 0.3F;
    }
    forward *= 0.98F;
    strafe *= 0.98F;
    body.sprinting = body.sprinting && forward > 0.0F && !keys_.sneak;
    if (body.jump_delay > 0) {
        --body.jump_delay;
    }

    // friction comes from the block half a block under the feet
    const Pos under{static_cast<int>(std::floor(body.x)), static_cast<int>(std::floor(body.y - 0.5)),
                    static_cast<int>(std::floor(body.z))};
    float slip = kAirFriction;
    float acceleration = body.sprinting ? 0.026F : 0.02F;
    if (body.on_ground) {
        float speed = body.sprinting ? 0.13F : 0.1F;
        if (bare(world_.name(under)) == "soul_sand") {
            speed *= 0.543F;
        }
        slip *= friction(under);
        acceleration = speed * (0.16277136F / (slip * slip * slip));
    }

    const float yaw = body.yaw * 3.1415927F / 180.0F;
    const float length = strafe * strafe + forward * forward;
    if (length >= 1.0e-4F) {
        const float factor = acceleration / std::max(std::sqrt(length), 1.0F);
        const float s = strafe * factor;
        const float f = forward * factor;
        motion[0] += s * table_cos(yaw) - f * table_sin(yaw);
        motion[2] += f * table_cos(yaw) + s * table_sin(yaw);
    }
    if (keys_.jump && body.on_ground && body.jump_delay <= 0) {
        motion[1] = kJump;
        body.jump_delay = kJumpDelay;
        if (body.sprinting) {
            motion[0] -= table_sin(yaw) * kSprintJump;
            motion[2] += table_cos(yaw) * kSprintJump;
        }
    }
    // climbing reads last tick's wall contact, before this tick moves
    if (climbable()) {
        motion[1] = std::max(motion[1], -kClimbSpeed);
        if (keys_.jump || body.collided_x || body.collided_z) {
            motion[1] = kClimbSpeed;
        }
        if (keys_.sneak && motion[1] < 0.0F) {
            motion[1] = 0.0F;
        }
    }

    const bool was_on_ground = body.on_ground;
    body.motion[0] = motion[0];
    body.motion[1] = motion[1];
    body.motion[2] = motion[2];
    move(motion[0], motion[1], motion[2]);
    if (!was_on_ground && body.on_ground) {
        body.jump_delay = 0;
    }
    float y = static_cast<float>(body.motion[1]);
    y = (y - kGravity) * kDrag;
    body.motion[0] = static_cast<float>(body.motion[0]) * slip;
    body.motion[1] = y;
    body.motion[2] = static_cast<float>(body.motion[2]) * slip;
}

Vec look(float yaw, float pitch) {
    const double y = yaw * kRadiansPerDegree;
    const double p = pitch * kRadiansPerDegree;
    return {-std::sin(y) * std::cos(p), -std::sin(p), std::cos(y) * std::cos(p)};
}

void rotation_to(const Vec& from, const Vec& to, float yaw, float& out_yaw, float& out_pitch) {
    const double dx = to.x - from.x;
    const double dy = to.y - from.y;
    const double dz = to.z - from.z;
    const auto target_yaw = static_cast<float>(std::atan2(-dx, dz) * kDegreesPerRadian);
    out_yaw = yaw + wrap_degrees(target_yaw - yaw);
    out_pitch = static_cast<float>(-std::atan2(dy, std::hypot(dx, dz)) * kDegreesPerRadian);
}

float movement_yaw(float yaw, bool forward, bool back, bool left, bool right) {
    const int moving = (forward ? 1 : 0) - (back ? 1 : 0);
    const int sideways = (left ? 1 : 0) - (right ? 1 : 0);
    float result = yaw;
    if (moving < 0) {
        result += 180.0F;
    }
    const float half = moving == 0 ? 1.0F : 0.5F;
    if (sideways > 0) {
        result -= 90.0F * half * (moving < 0 ? -1.0F : 1.0F);
    } else if (sideways < 0) {
        result += 90.0F * half * (moving < 0 ? -1.0F : 1.0F);
    }
    return result;
}

}
