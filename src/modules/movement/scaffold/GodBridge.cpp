#include "modules/movement/scaffold/GodBridge.hpp"

#include "engine/sdk/actor/Inventory.hpp"

#include <algorithm>
#include <cmath>
#include <deque>
#include <optional>
#include <string>

namespace bigtittes::engine::logic::scaffold {
namespace {

using Vec3 = std::array<double, 3>;
using Vec2 = std::array<double, 2>;

constexpr std::array<int, 8> kDirectionCycle{5, 4, 6, 1, 7, 2, 8, 3};
constexpr double kMouseAbort = 10.0 * 0.15;
constexpr int kTaskTickLimit = 40;
constexpr double kEdgeLookahead = 1.0;

struct Rotate {
    float yaw = 0.0F;
    float pitch = 0.0F;
};

struct State {
    bool activation_pending = true;
    bool rotation_pending = false;
    bool at_edge = false;
    bool task_blocks_update = false;
    int task_tick_limit = 0;
    int task_ticks = 0;
    bool has_task = false;
    bool fake_task_done = false;
    bool prev_left = false;
    bool prev_right = false;
    int blocks_placed = 0;
    int pending_direction = 0;
    int direction = 0;
    bool reversed = false;
    bool key_idle = true;
    bool pending_reversed = false;
    bool switching = false;
    std::optional<Vec2> target_pos;
    std::optional<Vec2> pending_pos;
    std::optional<Vec3> place_pos;
    std::optional<Rotate> target_rotation;
    std::deque<float> history;
    std::string held_block;
    Timer move_timer;
    Timer switch_timer;
    EdgeSneak edge;
};

State state;

int rotate_direction(int direction, int offset) {
    const auto found = std::find(kDirectionCycle.begin(), kDirectionCycle.end(), direction);
    const int index = found == kDirectionCycle.end() ? -1 : static_cast<int>(found - kDirectionCycle.begin());
    const int size = static_cast<int>(kDirectionCycle.size());
    const int raw = index + offset;
    return kDirectionCycle[static_cast<std::size_t>(raw < 0 ? raw % size + size : raw % size)];
}

std::array<double, 2> yaw_bounds(int direction) {
    switch (direction) {
    case 6:
        return {135.0, 45.0};
    case 8:
        return {315.0, 225.0};
    case 7:
        return {225.0, 135.0};
    case 5:
        return {45.0, 315.0};
    default:
        return {0.0, 0.0};
    }
}

bool task_done() {
    return state.has_task && (state.fake_task_done || !task().active);
}

void start_task(const Vec2& target, bool block_updates, bool restore_input, int limit) {
    submit_task(target[0], target[1], restore_input, false);
    state.has_task = true;
    state.fake_task_done = false;
    state.task_blocks_update = block_updates;
    state.task_ticks = 0;
    state.task_tick_limit = limit;
}

void fake_finished_task() {
    state.has_task = true;
    state.fake_task_done = true;
}

void release_controls() {
    release_rotation();
    cancel_task();
    restore_physical_input();
}

Vec2 placement_point(const Vec2& position, int direction, bool reversed) {
    const double fx = std::floor(position[0]);
    const double fz = std::floor(position[1]);
    const auto pick = [&](double rx, double rz, double nx, double nz) {
        return reversed ? Vec2{fx + rx, fz + rz} : Vec2{fx + nx, fz + nz};
    };
    switch (direction) {
    case 1:
        return pick(0.65, 0.35, 0.35, 0.65);
    case 2:
        return pick(0.65, 0.65, 0.35, 0.35);
    case 3:
        return pick(0.35, 0.65, 0.65, 0.35);
    case 4:
        return pick(0.35, 0.35, 0.65, 0.65);
    case 6:
        return pick(0.8, 0.8, 0.8, 0.2);
    case 8:
        return pick(0.2, 0.2, 0.2, 0.8);
    case 7:
        return pick(0.2, 0.8, 0.8, 0.8);
    case 5:
        return pick(0.8, 0.2, 0.2, 0.2);
    default:
        return position;
    }
}

bool should_reverse(const sdk::actor::View& player, int direction) {
    if (direction > 4) {
        const auto bounds = yaw_bounds(direction);
        return angular_distance(player.yaw, bounds[0]) <= angular_distance(player.yaw, bounds[1]);
    }
    return !state.reversed;
}

bool past_corner(const sdk::actor::View& player, int direction) {
    const double bx = std::floor(player.x);
    const double bz = std::floor(player.z);
    switch (direction) {
    case 1:
        return player.x - bx + (player.z - bz) > 1.0;
    case 2:
        return bx - player.x + (player.z - bz) > 1.0;
    case 3:
        return bx - player.x + (bz - player.z) > 1.0;
    case 4:
        return player.x - bx + (bz - player.z) > 1.0;
    case 6:
        return player.x - bx > 0.5;
    case 8:
        return bx - player.x > 0.5;
    case 7:
        return player.z - bz > 0.5;
    case 5:
        return bz - player.z > 0.5;
    default:
        return false;
    }
}

bool next_block_solid(const sdk::actor::View& player) {
    if (!state.target_pos && state.direction > 4) {
        return true;
    }
    double x = player.x;
    double z = player.z;
    switch (state.direction) {
    case 1:
        x += 0.2;
        z += 0.2;
        break;
    case 2:
        x -= 0.2;
        z += 0.2;
        break;
    case 3:
        x -= 0.2;
        z -= 0.2;
        break;
    case 4:
        x += 0.2;
        z -= 0.2;
        break;
    case 6:
        x += 0.25;
        z = (*state.target_pos)[1];
        break;
    case 8:
        x -= 0.25;
        z = (*state.target_pos)[1];
        break;
    case 7:
        x = (*state.target_pos)[0];
        z += 0.25;
        break;
    case 5:
        x = (*state.target_pos)[0];
        z -= 0.25;
        break;
    default:
        return true;
    }
    return !is_air(player.actor.address(), std::floor(x), placement_y(player), std::floor(z));
}

bool at_edge(const sdk::actor::View& player, int direction) {
    if (direction > 4) {
        if (!state.target_pos) {
            return false;
        }
        double x = player.x + player.motion[0] * kEdgeLookahead;
        double z = player.z + player.motion[2] * kEdgeLookahead;
        switch (direction) {
        case 6:
            x += -0.15;
            z = (*state.target_pos)[1];
            break;
        case 8:
            x -= -0.15;
            z = (*state.target_pos)[1];
            break;
        case 7:
            x = (*state.target_pos)[0];
            z += -0.15;
            break;
        case 5:
            x = (*state.target_pos)[0];
            z -= -0.15;
            break;
        default:
            break;
        }
        return is_air(player.actor.address(), std::floor(x), placement_y(player), std::floor(z));
    }
    return clear_below(player, 0.16F);
}

float rotation_speed(const sdk::actor::View& player, const Rotate& rotation, double divisor) {
    return static_cast<float>(std::min(2.0 + angular_distance(player.yaw, rotation.yaw) / divisor, 12.0));
}

void apply_fixed(const sdk::actor::View& player, const Rotate& target, double divisor) {
    rotate_to(target.yaw, target.pitch, rotation_speed(player, target, divisor), 0.5F, false);
}

void apply_scaled(const sdk::actor::View& player, const Rotate& target, double divisor) {
    rotate_to(target.yaw, target.pitch, rotation_speed(player, target, divisor), 0.0F, true);
}

Rotate diagonal_rotation(const sdk::actor::View& player, bool reversed) {
    double reversed_yaw = player.yaw;
    double forward_yaw = player.yaw;
    if (state.target_pos) {
        const Vec2& target = *state.target_pos;
        switch (state.direction) {
        case 6:
            reversed_yaw = 135.0 + 20.0 * (target[1] - player.z);
            forward_yaw = 45.0 + 20.0 * (target[1] - player.z);
            break;
        case 8:
            reversed_yaw = -45.0 - 20.0 * (target[1] - player.z);
            forward_yaw = -135.0 - 20.0 * (target[1] - player.z);
            break;
        case 7:
            reversed_yaw = -135.0 - 20.0 * (target[0] - player.x);
            forward_yaw = 135.0 + 20.0 * (player.x - target[0]);
            break;
        case 5:
            reversed_yaw = 45.0 + 20.0 * (target[0] - player.x);
            forward_yaw = -45.0 - 20.0 * (player.x - target[0]);
            break;
        default:
            break;
        }
    }
    return {static_cast<float>(reversed ? reversed_yaw : forward_yaw), state.move_timer.passed(300.0) ? 80.0F : 78.0F};
}

float side_of_path(const Scaffold& scaffold, const sdk::actor::View& player, const Vec2& path, int direction) {
    const int relative = static_cast<int>(std::hypot(path[0] - player.x, path[1] - player.z) +
                                          count_hotbar_blocks(scaffold, player.actor.address()));
    const Vec3 adjacent = offset_position({path[0], 0.0, path[1]}, relative, direction);
    return static_cast<float>((adjacent[0] - path[0]) * (player.z - path[1]) -
                              (adjacent[2] - path[1]) * (player.x - path[0]));
}

Rotate placement_rotation(const Scaffold& scaffold, const sdk::actor::View& player, const Vec2& point, int direction) {
    const float offset = 0.1F * side_of_path(scaffold, player, point, direction);
    const float yaw = direction == 1
        ? 135.0F - offset
        : (direction == 2 ? -135.0F - offset : (direction == 3 ? -45.0F - offset : 45.0F - offset));
    return {yaw, state.move_timer.elapsed() > 500.0 ? 83.0F : 81.0F};
}

Vec3 anchor_target(const sdk::actor::View& player, int direction) {
    const double y = player.motion[1] > 0.0F ? placement_y(player) + 1.0 : placement_y(player);
    Vec3 anchor{std::floor(player.x), y, std::floor(player.z)};
    if (is_air(player.actor.address(), anchor[0], anchor[1], anchor[2])) {
        anchor = offset_position(anchor, -1, direction);
        if (is_air(player.actor.address(), anchor[0], anchor[1], anchor[2])) {
            anchor = offset_position(anchor, 1, rotate_direction(direction, 2));
            if (is_air(player.actor.address(), anchor[0], anchor[1], anchor[2])) {
                anchor = offset_position(anchor, -2, rotate_direction(direction, 2));
            }
        }
    }
    return anchor;
}

bool ensure_block_selected(const Scaffold& scaffold, const sdk::actor::View& player) {
    const int slot = find_block_slot(scaffold, player.actor.address());
    if (slot == -1) {
        return false;
    }
    if (!state.held_block.empty() && held_name(player.actor.address()) != state.held_block) {
        const int matching = find_matching_slot(player.actor.address(), state.held_block);
        if (matching != -1) {
            select_slot(player.actor.address(), matching);
        } else if (sdk::actor::selected_slot(player.actor) != slot) {
            select_slot(player.actor.address(), slot);
        }
    }
    return true;
}

void reset_state() {
    state.activation_pending = true;
    state.target_pos.reset();
    state.has_task = false;
    state.fake_task_done = false;
    state.task_ticks = 0;
    state.target_rotation.reset();
    state.prev_left = false;
    state.prev_right = false;
    state.switching = false;
    state.at_edge = true;
    state.direction = 0;
    state.pending_direction = 0;
    state.history.clear();
    state.held_block.clear();
    state.pending_reversed = false;
    state.key_idle = true;
}

void update_bridge_input(const sdk::actor::View& player) {
    const bool edge = at_edge(player, state.direction);
    const bool diagonal = state.direction < 5;
    if (!edge) {
        state.move_timer.reset();
    }
    state.at_edge = edge;
    if (edge) {
        press(Key::back, false);
        press(Key::left, false);
        press(Key::right, false);
        return;
    }
    press(Key::back, true);
    if (!diagonal) {
        press(state.reversed ? Key::right : Key::left, true);
    } else {
        press(Key::left, false);
        press(Key::right, false);
    }
}

bool advance_task() {
    if (!state.has_task) {
        return false;
    }
    const bool completed = task_done();
    if (!completed && state.task_ticks < state.task_tick_limit) {
        ++state.task_ticks;
        return state.task_blocks_update;
    }
    if (completed) {
        state.task_ticks = 0;
        state.task_blocks_update = false;
        return false;
    }
    cancel_task();
    state.has_task = false;
    state.task_ticks = 0;
    state.task_blocks_update = false;
    return true;
}

bool rotation_off_target(const sdk::actor::View& player) {
    if (rotation().active) {
        if (angular_distance(player.yaw, rotation().yaw) > 4.0) {
            if (state.rotation_pending) {
                return true;
            }
        } else if (state.rotation_pending) {
            release_rotation();
            state.rotation_pending = false;
        }
    }
    return false;
}

bool should_release_control(const Scaffold& scaffold, const sdk::actor::View& player, float mouse_motion) {
    if (!rotation_claim()) {
        state.activation_pending = true;
        restore_physical_input();
        return true;
    }
    if (!ensure_block_selected(scaffold, player)) {
        state.activation_pending = true;
        release_movement_keys();
        return true;
    }
    if (!physical(Key::back)) {
        if (!next_block_solid(player)) {
            return false;
        }
        release_movement_keys();
        state.activation_pending = true;
        return true;
    }
    state.history.push_front(mouse_motion);
    while (state.history.size() > 6) {
        state.history.pop_back();
    }
    float total = 0.0F;
    for (const float value : state.history) {
        total += value;
    }
    if (total >= kMouseAbort) {
        release_movement_keys();
        state.activation_pending = true;
        return true;
    }
    return false;
}

bool update_placement(const Scaffold& scaffold, const sdk::actor::View& player) {
    const double bx = std::floor(player.x);
    const double bz = std::floor(player.z);
    const double py = placement_y(player);
    if (!valid_block(scaffold, player.actor.address(), sdk::actor::selected_slot(player.actor))) {
        state.place_pos.reset();
        state.blocks_placed = 0;
        return true;
    }
    const int current = cardinal_direction(player.yaw);
    if (state.direction != 0 && current != state.direction) {
        state.place_pos.reset();
        state.blocks_placed = 0;
    }
    state.direction = current;
    const Vec3 player_block{bx, py, bz};
    const Vec3 one = offset_position(player_block, 1, state.direction);
    const Vec3 two = offset_position(player_block, 2, state.direction);
    const auto air = [&](const Vec3& at) {
        return is_air(player.actor.address(), at[0], at[1], at[2]);
    };
    if (!state.place_pos && player.on_ground) {
        if (air(player_block)) {
            state.place_pos = player_block;
        } else if (air(one)) {
            state.place_pos = one;
        } else if (air(two)) {
            state.place_pos = two;
        }
    } else if (state.place_pos) {
        const int activation = scaffold.activation_blocks();
        if (state.blocks_placed >= activation) {
            state.reversed = should_reverse(player, state.direction);
            state.target_pos =
                placement_point({(*state.place_pos)[0], (*state.place_pos)[2]}, state.direction, state.reversed);
            state.held_block = held_name(player.actor.address());
            if (!physical(Key::jump)) {
                start_task(*state.target_pos, true, false, kTaskTickLimit);
                state.target_rotation = diagonal_rotation(player, state.reversed);
                apply_fixed(player, *state.target_rotation, 15.0);
            }
            state.blocks_placed = 0;
            state.place_pos.reset();
            state.move_timer.reset();
            return false;
        }
        if (!air(*state.place_pos)) {
            ++state.blocks_placed;
            const Vec3 next = offset_position(*state.place_pos, 1, state.direction);
            const bool next_empty = air(next);
            if (next_empty && state.blocks_placed < activation) {
                state.place_pos = next;
            } else if (!next_empty) {
                state.place_pos.reset();
                state.blocks_placed = 0;
            }
        } else if (placement_drifted(*state.place_pos, player_block, state.direction, activation,
                                     state.blocks_placed)) {
            state.place_pos.reset();
            state.blocks_placed = 0;
        }
    }
    return true;
}

bool handle_direction_switch(const Scaffold& scaffold, const sdk::actor::View& player) {
    if (state.has_task && task_done() && state.switching && state.pending_pos) {
        state.at_edge = true;
        state.has_task = false;
        state.target_pos = state.pending_pos;
        state.direction = state.pending_direction;
        state.reversed = state.pending_reversed;
        state.switching = false;
        release_movement_keys();
        state.move_timer.reset();
        state.switch_timer.reset();
        if (state.direction < 5) {
            const Rotate target = placement_rotation(
                scaffold, player, placement_point(*state.target_pos, state.direction, state.reversed), state.direction);
            apply_scaled(player, target, 15.0);
        } else {
            apply_scaled(player, diagonal_rotation(player, state.reversed), 12.0);
        }
        state.rotation_pending = true;
        return true;
    }
    const bool left = physical(Key::left);
    const bool right = physical(Key::right);
    if (!state.switching) {
        bool left_transition = false;
        bool right_transition = false;
        if (state.key_idle) {
            left_transition = left && !state.prev_left;
            right_transition = right && !state.prev_right;
        } else {
            left_transition = !left && state.prev_left;
            right_transition = !right && state.prev_right;
        }
        state.prev_left = left;
        state.prev_right = right;
        if (state.key_idle && state.switch_timer.passed(0.0)) {
            state.key_idle = !left_transition && !right_transition;
            if (left_transition) {
                state.pending_direction = rotate_direction(state.direction, 1);
            } else if (right_transition) {
                state.pending_direction = rotate_direction(state.direction, -1);
            }
        } else if (!state.key_idle) {
            state.key_idle = left_transition || right_transition;
            if (left_transition) {
                state.pending_direction = rotate_direction(state.direction, -1);
            } else if (right_transition) {
                state.pending_direction = rotate_direction(state.direction, 1);
            }
        } else {
            if (left) {
                press(Key::left, false);
            } else if (right) {
                press(Key::right, false);
            }
            return false;
        }
        state.switching = left_transition || right_transition;
    }
    if (state.switching) {
        state.has_task = false;
        const Vec3 player_block{std::floor(player.x), placement_y(player), std::floor(player.z)};
        if (!(is_air(player.actor.address(), player_block[0], player_block[1], player_block[2]) || clear_below(player, 0.2F) ||
              past_corner(player, state.direction))) {
            state.pending_reversed = should_reverse(player, state.pending_direction);
            state.pending_pos =
                placement_point({player_block[0], player_block[2]}, state.pending_direction, state.pending_reversed);
            release_controls();
            if ((state.direction > 4 && !state.reversed &&
                 state.pending_direction == rotate_direction(state.direction, -1)) ||
                (state.direction > 4 && state.reversed &&
                 state.pending_direction == rotate_direction(state.direction, 1))) {
                fake_finished_task();
            } else if (std::abs(player.x - (*state.pending_pos)[0]) > 0.15 ||
                       std::abs(player.z - (*state.pending_pos)[1]) > 0.15) {
                start_task(*state.pending_pos, true, false, kTaskTickLimit);
            } else {
                fake_finished_task();
            }
        } else if (!state.reversed) {
            if (left && at_edge(player, state.direction)) {
                press(Key::left, false);
            } else if (right) {
                press(Key::right, false);
            }
        } else if (right && at_edge(player, state.direction)) {
            press(Key::right, false);
        } else if (left) {
            press(Key::left, false);
        }
    }
    return false;
}

bool recover_if_stuck(const sdk::actor::View& player) {
    if (!state.move_timer.passed(800.0)) {
        return false;
    }
    const Vec3 anchor = anchor_target(player, state.direction);
    state.target_pos = placement_point({anchor[0], anchor[2]}, state.direction, state.reversed);
    state.target_rotation = diagonal_rotation(player, state.reversed);
    apply_fixed(player, *state.target_rotation, 15.0);
    start_task(*state.target_pos, true, false, kTaskTickLimit);
    state.at_edge = true;
    state.move_timer.reset();
    return true;
}

void update_rotation(const Scaffold& scaffold, const sdk::actor::View& player) {
    if (state.direction == 0) {
        state.target_rotation = Rotate{player.yaw, 90.0F};
        return;
    }
    const std::optional<Rotate> previous = state.target_rotation;
    if (state.direction < 5 && state.target_pos) {
        state.target_rotation = placement_rotation(
            scaffold, player, placement_point(*state.target_pos, state.direction, state.reversed), state.direction);
    } else {
        state.target_rotation = diagonal_rotation(player, state.reversed);
    }
    if (!rotation().active || !previous || previous->yaw != state.target_rotation->yaw ||
        previous->pitch != state.target_rotation->pitch) {
        apply_fixed(player, *state.target_rotation, 15.0);
    }
}

}

int cardinal_direction(float yaw) {
    const double turned = std::fmod(std::fmod(yaw + 180.0, 360.0) + 360.0, 360.0);
    if (turned > 315.0 || turned <= 45.0) {
        return 7;
    }
    if (turned <= 135.0) {
        return 8;
    }
    if (turned <= 225.0) {
        return 5;
    }
    return 6;
}

std::array<double, 3> offset_position(std::array<double, 3> position, int distance, int direction) {
    const double d = distance;
    switch (direction) {
    case 1:
        position[0] += d;
        position[2] += d;
        break;
    case 2:
        position[0] -= d;
        position[2] += d;
        break;
    case 3:
        position[0] -= d;
        position[2] -= d;
        break;
    case 4:
        position[0] += d;
        position[2] -= d;
        break;
    case 6:
        position[0] += d;
        break;
    case 8:
        position[0] -= d;
        break;
    case 7:
        position[2] += d;
        break;
    case 5:
        position[2] -= d;
        break;
    default:
        break;
    }
    return position;
}

bool placement_drifted(const std::array<double, 3>& placement, const std::array<double, 3>& player, int direction,
                       double activation, int placed) {
    const std::size_t perpendicular = direction % 2 == 0 ? 2 : 0;
    if (direction > 4 && placement[perpendicular] != player[perpendicular]) {
        return true;
    }
    if ((direction < 5 && std::abs(placement[0] - player[0]) >= 4.0) || std::abs(placement[2] - player[2]) >= 4.0) {
        return true;
    }
    if (placement[1] != player[1]) {
        return true;
    }
    const auto origin = offset_position(placement, -placed, direction);
    const double dx = origin[0] - player[0];
    const double dy = origin[1] - player[1];
    const double dz = origin[2] - player[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz) > activation + 2.0;
}

float direction_rotation_speed(float yaw, int direction) {
    double target = yaw;
    switch (direction) {
    case 6:
        target = 90.0;
        break;
    case 8:
        target = 270.0;
        break;
    case 7:
        target = 0.0;
        break;
    case 5:
        target = 180.0;
        break;
    default:
        break;
    }
    return static_cast<float>(std::min(2.0 + angular_distance(yaw, target) / 8.0, 12.0));
}

void god_bridge_enable() {
    state = {};
    state.activation_pending = true;
}

void god_bridge_disable() {
    release_controls();
    reset_state();
}

void god_bridge_frame(const sdk::actor::View& player) {
    if (!state.activation_pending && state.direction != 0 && !state.switching && !state.task_blocks_update &&
        state.target_rotation && placement_ready(player, state.direction)) {
        use_item();
    }
}

void god_bridge_tick(const Scaffold& scaffold, const sdk::actor::View& player, float mouse_motion) {
    if (state.activation_pending) {
        edge_sneak_tick(scaffold, player, state.edge);
    }
    if (!(state.activation_pending || state.rotation_pending || state.task_blocks_update)) {
        update_bridge_input(player);
    }
    if (state.activation_pending) {
        if (state.has_task || state.target_rotation) {
            release_controls();
            edge_sneak_enable(scaffold, state.edge);
        }
        reset_state();
        state.activation_pending = update_placement(scaffold, player);
        if (!state.activation_pending) {
            press(Key::sneak, scaffold.prevent_double_shift() && physical(Key::sneak));
        }
        return;
    }
    if (should_release_control(scaffold, player, mouse_motion)) {
        release_rotation();
        edge_sneak_enable(scaffold, state.edge);
        return;
    }
    const bool advancing = advance_task();
    if (advancing || rotation_off_target(player)) {
        return;
    }
    if (handle_direction_switch(scaffold, player)) {
        return;
    }
    if (recover_if_stuck(player)) {
        return;
    }
    update_rotation(scaffold, player);
    update_bridge_input(player);
}

}
