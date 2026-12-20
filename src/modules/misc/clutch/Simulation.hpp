#pragma once

#include "modules/misc/blockIn/Placement.hpp"

#include <optional>

namespace bigtittes::engine::logic::clutch {

using block_in::Box;
using block_in::Pos;
using block_in::Vec;
using block_in::World;

// the movement keys of one tick
struct Keys {
    bool forward = false;
    bool back = false;
    bool left = false;
    bool right = false;
    bool jump = false;
    bool sneak = false;
};

// the simulated player: feet position, motion and view
struct Body {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    double motion[3]{};
    float yaw = 0.0F;
    float pitch = 0.0F;
    bool on_ground = false;
    bool sprinting = false;
    bool collided_horizontally = false;
    bool collided_x = false;
    bool collided_z = false;
    // ticks before the next jump, set to 10 by a jump and cleared on landing
    int jump_delay = 0;
    double half_width = 0.3;
    double height = 1.8;
    double eye_height = 1.62;

    [[nodiscard]] Box box() const {
        return {{x - half_width, y, z - half_width}, {x + half_width, y + height, z + half_width}};
    }
    [[nodiscard]] Vec position() const {
        return {x, y, z};
    }
    [[nodiscard]] Vec eye() const {
        return {x, y + eye_height, z};
    }
};

// a turn towards a fixed rotation: one tick moves
// at most speed * kSpeedScale degrees split over both axes in proportion to what each has left
struct Aim {
    float yaw = 0.0F;
    float pitch = 0.0F;
    float target_yaw = 0.0F;
    float target_pitch = 0.0F;
    float speed = 1.0F;
    bool linear = false;
    float travelled = 0.0F;

    [[nodiscard]] bool complete() const;
    void set_target(float yaw, float pitch);
    void step(float fraction = 1.0F);
};

// clutch speeds are written as (angle / 1.8) / ticks, so 1.8 turns them back into degrees a tick
inline constexpr float kSpeedScale = 1.8F;

struct Snapshot {
    Body body;
    Keys keys;
};

// a copy of the player stepped tick by tick through the game's movement rules, in float like the game: 0.08 gravity,
// 0.98 drag, 0.91 air friction times the block's own, 0.42 jump with a 10 tick delay, 0.5625 step up
class Simulation {
public:
    Simulation(World& world, const Body& body, const Keys& snapshot);

    [[nodiscard]] Body& body() {
        return body_;
    }
    [[nodiscard]] const Body& body() const {
        return body_;
    }
    [[nodiscard]] Vec position() const {
        return body_.position();
    }
    [[nodiscard]] const Keys& keys() const {
        return keys_;
    }
    [[nodiscard]] Snapshot snapshot() const {
        return {body_, keys_};
    }
    void apply(const Snapshot& snapshot) {
        body_ = snapshot.body;
    }

    void restore_snapshot_input() {
        keys_ = snapshot_;
    }
    // the clutch rewrites its keys mid-search (counter motion), the snapshot has to follow
    void set_snapshot(const Keys& snapshot) {
        snapshot_ = snapshot;
    }
    void set_forward_only();
    void clear_input() {
        keys_ = {};
    }
    void set_directional(bool forward, bool back, bool left, bool right);
    void set_input(bool forward, bool back, bool left, bool right, bool jump, bool sneak);
    // the jump key is let go after the first simulated tick
    void finish() {
        keys_.jump = false;
    }

    // the rotation on the simulated player: a visible aim turns the body, a silent one only the
    // rotation the placement ray uses
    void set_aim(std::optional<Aim> aim, bool silent);
    [[nodiscard]] std::optional<Aim>& aim() {
        return aim_;
    }
    [[nodiscard]] float aim_yaw() const;
    [[nodiscard]] float aim_pitch() const;
    void update_rotation();
    void tick(bool update_rotation = true);

private:
    void move(double dx, double dy, double dz);
    [[nodiscard]] bool climbable();
    [[nodiscard]] float friction(const Pos& pos);

    World& world_;
    Body body_;
    Keys snapshot_;
    Keys keys_;
    std::optional<Aim> aim_;
    bool silent_ = false;
};

// the view direction for a yaw/pitch
[[nodiscard]] Vec look(float yaw, float pitch);
// the rotation from `from` to `to`, its yaw unwrapped next to `yaw`
void rotation_to(const Vec& from, const Vec& to, float yaw, float& out_yaw, float& out_pitch);
// where the held keys walk for a view yaw
[[nodiscard]] float movement_yaw(float yaw, bool forward, bool back, bool left, bool right);

}
