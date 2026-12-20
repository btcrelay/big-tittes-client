#pragma once

#include "modules/movement/scaffold/Scaffold.hpp"
#include "engine/sdk/actor/View.hpp"

#include <chrono>
#include <cstdint>
#include <string>

namespace bigtittes::engine::logic::scaffold {

using Clock = std::chrono::steady_clock;
using client::feature::impl::movement::Scaffold;

enum class Key {
    forward,
    back,
    left,
    right,
    jump,
    sneak,
};

struct Hit {
    bool block = false;
    int x = 0;
    int y = 0;
    int z = 0;
    int face = -1;
    double point[3]{};
};

class Timer {
public:
    void reset() {
        at_ = Clock::now();
    }
    [[nodiscard]] double elapsed() const {
        return std::chrono::duration<double, std::milli>(Clock::now() - at_).count();
    }
    [[nodiscard]] bool passed(double milliseconds) const {
        return elapsed() >= milliseconds;
    }

private:
    Clock::time_point at_ = Clock::now();
};

[[nodiscard]] bool physical(Key key);
void press(Key key, bool down);
void restore_physical_input();
void release_movement_keys();
void release_all_input();
void apply_input(std::uintptr_t state);

[[nodiscard]] bool is_air(std::uintptr_t actor, double x, double y, double z);
[[nodiscard]] bool clear_below(const sdk::actor::View& player, float shrink);
[[nodiscard]] double placement_y(const sdk::actor::View& player);
[[nodiscard]] bool game_hit(std::uintptr_t actor, Hit& out);
[[nodiscard]] Hit raycast(const sdk::actor::View& player, float yaw, float pitch, double reach);
[[nodiscard]] bool placement_ready(const sdk::actor::View& player, int direction);
void use_item();
[[nodiscard]] bool build_block(std::uintptr_t actor, int x, int y, int z, int face);
void release_click();
void hold_use(bool held);

[[nodiscard]] bool valid_block(const Scaffold& scaffold, std::uintptr_t actor, int slot);
[[nodiscard]] int find_block_slot(const Scaffold& scaffold, std::uintptr_t actor);
[[nodiscard]] int find_matching_slot(std::uintptr_t actor, const std::string& name);
[[nodiscard]] std::string held_name(std::uintptr_t actor);
[[nodiscard]] int count_hotbar_blocks(const Scaffold& scaffold, std::uintptr_t actor);
void select_slot(std::uintptr_t actor, int slot);

struct Rotation {
    bool active = false;
    float yaw = 0.0F;
    float pitch = 0.0F;
    float speed = 2.0F;
    float tolerance = 0.0F;
    bool scale_axes = false;
};

void rotate_to(float yaw, float pitch, float speed, float tolerance, bool scale_axes);
void release_rotation();
[[nodiscard]] const Rotation& rotation();
void apply_rotation(const sdk::actor::View& player, float* delta);

struct EdgeSneak {
    Timer sneak_timer;
    double sneak_delay = 0.0;
    bool sneak_was_down = false;
};

void edge_sneak_enable(const Scaffold& scaffold, EdgeSneak& edge);
void edge_sneak_tick(const Scaffold& scaffold, const sdk::actor::View& player, EdgeSneak& edge);

struct MoveTask {
    bool active = false;
    bool completed = false;
    bool restore_input = true;
    bool wait_for_ground = false;
    bool reached = false;
    double x = 0.0;
    double z = 0.0;
    // how close on each axis counts as arrived
    double tolerance = 0.2;
};

void submit_task(double x, double z, bool restore_input, bool wait_for_ground, double tolerance = 0.2);
void cancel_task();
[[nodiscard]] MoveTask& task();
void tick_task(const sdk::actor::View& player);

[[nodiscard]] bool& rotation_claim();
[[nodiscard]] double angular_distance(double first, double second);

}
