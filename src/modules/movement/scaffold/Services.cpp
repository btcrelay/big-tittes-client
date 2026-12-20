#include "modules/movement/scaffold/Services.hpp"

#include "engine/memory/Access.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/world/Hit.hpp"
#include "engine/abi/Call.hpp"
#include "engine/math/Angle.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

namespace bigtittes::engine::logic::scaffold {
namespace {

constexpr double kRadians = kDegreesPerRadian;
constexpr double kDegreesPerStep = 0.15;
constexpr double kReferenceFrameMs = 1000.0 / 120.0;
using sdk::actor::kHotbarSlots;
constexpr std::uintptr_t kPlayerGameMode = layout::GameMode::PlayerGameMode;
constexpr std::uintptr_t kBuildBlockSlot = layout::GameMode::BuildBlockSlot;

enum class Force {
    none,
    on,
    off,
};

struct Binding {
    std::uint32_t bits;
    std::uint32_t pressed;
};

constexpr std::array<Binding, 6> kBindings{{
    {sdk::actor::move_forward, 0},
    {sdk::actor::move_back, 0},
    {sdk::actor::move_left, 0},
    {sdk::actor::move_right, 0},
    {sdk::actor::move_jump, sdk::actor::move_jump_pressed},
    {sdk::actor::move_sneak, sdk::actor::move_sneak_pressed},
}};

std::array<Force, 6> forces{};
Rotation current_rotation;
bool right_held = false;
bool use_held = false;
bool retap = false;
Clock::time_point right_down_at{};
constexpr double kClickHoldMs = 30.0;
constexpr double kFaceMargin = 0.12;
constexpr double kClickIntervalMs = 70.0;
Clock::time_point rotated_at{};
MoveTask current_task;

double movement_step(const sdk::actor::View& player, Key key) {
    double step = 0.2;
    if (player.sneaking && player.on_ground) {
        step = 0.06;
    } else if (key == Key::forward) {
        step = 0.3;
    }
    if (!player.on_ground) {
        step *= 0.02;
    }
    return step;
}

void apply_movement_toward(const sdk::actor::View& player, double remaining_x, double remaining_z) {
    const double yaw = player.yaw;
    const std::array<double, 4> headings{yaw, std::fmod(yaw + 90.0, 360.0), std::fmod(yaw + 180.0, 360.0),
                                         std::fmod(yaw + 270.0, 360.0)};
    const std::array<Key, 4> keys{Key::forward, Key::right, Key::back, Key::left};
    const double target_x = player.x + remaining_x;
    const double target_z = player.z + remaining_z;
    double projected_x = player.x + player.motion[0];
    double projected_z = player.z + player.motion[2];
    double best = std::hypot(target_x - projected_x, target_z - projected_z);
    for (std::size_t index = 0; index < keys.size(); ++index) {
        const double radians = headings[index] / kRadians;
        const double step = movement_step(player, keys[index]);
        const double candidate_x = projected_x + step * -std::sin(radians);
        const double candidate_z = projected_z + step * std::cos(radians);
        const double distance = std::hypot(target_x - candidate_x, target_z - candidate_z);
        const bool closer = distance < best;
        if (closer) {
            projected_x = candidate_x;
            projected_z = candidate_z;
            best = distance;
        }
        press(keys[index], closer);
    }
}

}

bool physical(Key key) {
    return platform::input::held(static_cast<platform::input::Action>(key));
}

void press(Key key, bool down) {
    forces[static_cast<std::size_t>(key)] = down ? Force::on : Force::off;
}

void restore_physical_input() {
    forces.fill(Force::none);
}

void release_movement_keys() {
    for (const Key key : {Key::forward, Key::back, Key::left, Key::right}) {
        press(key, false);
    }
}

void release_all_input() {
    for (const Key key : {Key::forward, Key::back, Key::left, Key::right, Key::jump, Key::sneak}) {
        press(key, false);
    }
}

void release_use();

void apply_input(std::uintptr_t state) {
    release_use();
    if (state == 0) {
        return;
    }
    const std::uint32_t raw = sdk::actor::move_input(state);
    for (std::size_t index = 0; index < kBindings.size(); ++index) {
        if (forces[index] == Force::none) {
            continue;
        }
        if (forces[index] == Force::off && !physical(static_cast<Key>(index))) {
            sdk::actor::set_move_input(state, kBindings[index].bits, false);
            forces[index] = Force::none;
            continue;
        }
        const bool down = forces[index] == Force::on;
        sdk::actor::set_move_input(state, kBindings[index].bits, down);
        if (down && kBindings[index].pressed != 0 && (raw & kBindings[index].bits) == 0) {
            sdk::actor::set_move_input(state, kBindings[index].pressed, true);
        }
    }
}

bool is_air(std::uintptr_t actor, double x, double y, double z) {
    const std::uintptr_t block = sdk::world::block_at(sdk::LocalPlayer::from_address(actor), static_cast<int>(std::floor(x)),
                                                      static_cast<int>(std::floor(y)), static_cast<int>(std::floor(z)));
    // unknown is not air, otherwise every edge check fires where block reads are unavailable
    if (block == 0) {
        return false;
    }
    const std::string name = sdk::world::block_name(block);
    if (name.empty()) {
        return false;
    }
    return name == "air" || name.ends_with(".air") || name.ends_with(":air");
}

bool clear_below(const sdk::actor::View& player, float shrink) {
    const double min_x = player.low[0] + shrink + player.motion[0];
    const double max_x = player.high[0] - shrink + player.motion[0];
    const double min_z = player.low[2] + shrink + player.motion[2];
    const double max_z = player.high[2] - shrink + player.motion[2];
    const int y = static_cast<int>(std::floor(player.low[1] - 0.5F));
    for (int x = static_cast<int>(std::floor(min_x)); x <= static_cast<int>(std::floor(max_x)); ++x) {
        for (int z = static_cast<int>(std::floor(min_z)); z <= static_cast<int>(std::floor(max_z)); ++z) {
            if (sdk::world::solid_or_unknown_at(sdk::LocalPlayer::from_address(player.actor.address()), x, y, z)) {
                return false;
            }
        }
    }
    return true;
}

double placement_y(const sdk::actor::View& player) {
    const double feet = player.y;
    const double fraction = feet - std::floor(feet);
    return std::abs(fraction - 0.5) < 1.0e-3 ? std::floor(feet) : std::floor(feet - 1.0 + 1.0e-4);
}

bool game_hit(std::uintptr_t actor, Hit& out) {
    sdk::world::Hit hit;
    out = {};
    if (!sdk::world::hit_result(sdk::LocalPlayer::from_address(actor), hit)) {
        return false;
    }
    out.block = hit.block;
    out.face = hit.face;
    out.x = hit.x;
    out.y = hit.y;
    out.z = hit.z;
    for (int axis = 0; axis < 3; ++axis) {
        out.point[axis] = hit.point[axis];
    }
    return true;
}

Hit raycast(const sdk::actor::View& player, float yaw, float pitch, double reach) {
    const double yaw_radians = yaw / kRadians;
    const double pitch_radians = pitch / kRadians;
    const double direction[3]{-std::sin(yaw_radians) * std::cos(pitch_radians), -std::sin(pitch_radians),
                              std::cos(yaw_radians) * std::cos(pitch_radians)};
    const double origin[3]{player.x, player.y + 1.62, player.z};
    int cell[3]{};
    int step[3]{};
    double next[3]{};
    double delta[3]{};
    for (int axis = 0; axis < 3; ++axis) {
        cell[axis] = static_cast<int>(std::floor(origin[axis]));
        step[axis] = direction[axis] > 0.0 ? 1 : -1;
        delta[axis] = direction[axis] == 0.0 ? 1.0e30 : std::abs(1.0 / direction[axis]);
        const double boundary = direction[axis] > 0.0 ? cell[axis] + 1.0 - origin[axis] : origin[axis] - cell[axis];
        next[axis] = direction[axis] == 0.0 ? 1.0e30 : boundary * delta[axis];
    }
    static constexpr int kFaces[3][2]{{5, 4}, {1, 0}, {3, 2}};
    for (int guard = 0; guard < 64; ++guard) {
        const int axis = next[0] < next[1] ? (next[0] < next[2] ? 0 : 2) : (next[1] < next[2] ? 1 : 2);
        if (next[axis] > reach) {
            break;
        }
        const double travelled = next[axis];
        cell[axis] += step[axis];
        next[axis] += delta[axis];
        if (sdk::world::solid_or_unknown_at(sdk::LocalPlayer::from_address(player.actor.address()), cell[0], cell[1], cell[2])) {
            Hit hit{true, cell[0], cell[1], cell[2], kFaces[axis][step[axis] > 0 ? 1 : 0]};
            for (int index = 0; index < 3; ++index) {
                hit.point[index] = origin[index] + direction[index] * travelled;
            }
            return hit;
        }
    }
    return {};
}

int bridge_face(int direction) {
    switch (direction) {
    case 6:
        return 5;
    case 8:
        return 4;
    case 7:
        return 3;
    case 5:
        return 2;
    default:
        return -1;
    }
}

bool placement_ready(const sdk::actor::View& player, int direction) {
    Hit hit;
    if (!game_hit(player.actor.address(), hit) || !hit.block || hit.y != static_cast<int>(placement_y(player)) || hit.face < 2) {
        return false;
    }
    const int wanted = bridge_face(direction);
    if (wanted != -1 && hit.face != wanted) {
        return false;
    }
    return hit.point[1] <= hit.y + 1.0 - kFaceMargin;
}

bool build_block(std::uintptr_t actor, int x, int y, int z, int face) {
    std::uintptr_t game_mode = 0;
    std::uintptr_t owner = 0;
    std::uintptr_t table = 0;
    std::uintptr_t function = 0;
    if (!sdk::entity::read_bytes(actor + kPlayerGameMode, &game_mode, sizeof(game_mode)) || game_mode == 0) {
        return false;
    }
    if (!sdk::entity::read_bytes(game_mode + 8, &owner, sizeof(owner)) || owner != actor) {
        return false;
    }
    if (!sdk::entity::read_bytes(game_mode, &table, sizeof(table)) || table == 0 ||
        !sdk::entity::read_bytes(table + kBuildBlockSlot, &function, sizeof(function))) {
        return false;
    }
    if (!memory::in_image(function)) {
        return false;
    }
    using BuildBlock = bool(BIGTITTES_GAME_CALL*)(std::uintptr_t, const std::int32_t*, std::uint8_t, bool, bool);
    const std::int32_t position[3]{x, y, z};
    const bool placed =
        reinterpret_cast<BuildBlock>(function)(game_mode, position, static_cast<std::uint8_t>(face), false, true);
    return placed;
}

void send_right(bool down) {
    platform::input::send(platform::input::Action::use, down);
}

void use_item() {
    if (right_held || use_held ||
        std::chrono::duration<double, std::milli>(Clock::now() - right_down_at).count() < kClickIntervalMs) {
        return;
    }
    retap = platform::input::held(platform::input::Action::use);
    send_right(retap ? false : true);
    right_held = true;
    right_down_at = Clock::now();
}

void release_use() {
    if (right_held && std::chrono::duration<double, std::milli>(Clock::now() - right_down_at).count() >= kClickHoldMs) {
        send_right(retap ? platform::input::held(platform::input::Action::use) : false);
        right_held = false;
    }
}

void hold_use(bool held) {
    if (held == use_held) {
        return;
    }
    if (right_held) {
        send_right(false);
        right_held = false;
    }
    send_right(held);
    use_held = held;
}

void release_click() {
    hold_use(false);
    if (right_held) {
        send_right(retap && platform::input::held(platform::input::Action::use));
        right_held = false;
    }
}

bool valid_block(const Scaffold& scaffold, std::uintptr_t actor, int slot) {
    sdk::actor::HeldItem item;
    if (!sdk::actor::hotbar_item(sdk::Actor::from_address(actor), slot, item) || item.count == 0 || !item.block) {
        return false;
    }
    if (scaffold.blacklist() && sdk::actor::item_matches(item, slot + 1, scaffold.blacklisted())) {
        return false;
    }
    return !scaffold.whitelist() || sdk::actor::item_matches(item, slot + 1, scaffold.whitelisted());
}

int find_block_slot(const Scaffold& scaffold, std::uintptr_t actor) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (valid_block(scaffold, actor, slot)) {
            return slot;
        }
    }
    return -1;
}

int find_matching_slot(std::uintptr_t actor, const std::string& name) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(sdk::Actor::from_address(actor), slot, item) && item.count > 0 && item.name == name) {
            return slot;
        }
    }
    return -1;
}

std::string held_name(std::uintptr_t actor) {
    sdk::actor::HeldItem item;
    return sdk::actor::held_item(sdk::Actor::from_address(actor), item) && item.count > 0 ? item.name : std::string{};
}

int count_hotbar_blocks(const Scaffold& scaffold, std::uintptr_t actor) {
    int total = 0;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (valid_block(scaffold, actor, slot) && sdk::actor::hotbar_item(sdk::Actor::from_address(actor), slot, item)) {
            total += item.count;
        }
    }
    return total;
}

void select_slot(std::uintptr_t actor, int slot) {
    sdk::actor::select_slot(sdk::Actor::from_address(actor), slot);
}

void rotate_to(float yaw, float pitch, float speed, float tolerance, bool scale_axes) {
    current_rotation.active = true;
    current_rotation.yaw = yaw;
    current_rotation.pitch = pitch;
    current_rotation.speed = std::clamp(speed, 2.0F, 12.0F);
    current_rotation.tolerance = tolerance;
    current_rotation.scale_axes = scale_axes;
}

void release_rotation() {
    current_rotation = {};
}

const Rotation& rotation() {
    return current_rotation;
}

void apply_rotation(const sdk::actor::View& player, float* delta) {
    const auto now = Clock::now();
    const double frames =
        std::clamp(std::chrono::duration<double, std::milli>(now - rotated_at).count() / kReferenceFrameMs, 0.0, 12.0);
    rotated_at = now;
    if (!current_rotation.active || delta == nullptr) {
        return;
    }
    const double yaw_error = wrap_degrees(static_cast<double>(current_rotation.yaw - player.yaw));
    const double pitch_error = wrap_degrees(static_cast<double>(current_rotation.pitch - player.pitch));
    const auto step_for = [frames](double error, double other, bool scale, float speed, float tolerance) {
        const double absolute = std::abs(error);
        if (absolute <= std::max<double>(tolerance, kDegreesPerStep)) {
            return 0.0;
        }
        double step = speed * 0.25;
        const double ratio = std::abs(other) > 0.0 ? absolute / std::abs(other) : 1.0;
        if (scale && ratio < 1.0) {
            step *= ratio;
        }
        step = (step + absolute * 0.05) * kDegreesPerStep * frames;
        step = std::min(step, absolute);
        return error > 0.0 ? step : -step;
    };
    delta[1] += static_cast<float>(step_for(yaw_error, pitch_error, current_rotation.scale_axes, current_rotation.speed,
                                            current_rotation.tolerance));
    delta[0] -= static_cast<float>(step_for(pitch_error, yaw_error, current_rotation.scale_axes, current_rotation.speed,
                                            current_rotation.tolerance));
}

void submit_task(double x, double z, bool restore_input, bool wait_for_ground, double tolerance) {
    current_task = {true, false, restore_input, wait_for_ground, false, x, z, tolerance};
}

void cancel_task() {
    if (current_task.active) {
        current_task.completed = true;
    }
}

MoveTask& task() {
    return current_task;
}

void tick_task(const sdk::actor::View& player) {
    if (!current_task.active) {
        return;
    }
    const double remaining_x = current_task.x - player.x;
    const double remaining_z = current_task.z - player.z;
    if (!current_task.completed) {
        if (std::abs(remaining_x) <= current_task.tolerance && std::abs(remaining_z) <= current_task.tolerance) {
            current_task.reached = true;
            current_task.completed = true;
        } else if (current_task.reached && (!current_task.wait_for_ground || player.on_ground)) {
            current_task.completed = true;
        }
    }
    if (current_task.completed) {
        if (current_task.restore_input) {
            restore_physical_input();
        } else {
            release_movement_keys();
        }
        current_task.active = false;
        return;
    }
    press(Key::sneak, physical(Key::sneak));
    apply_movement_toward(player, remaining_x, remaining_z);
}

bool& rotation_claim() {
    static bool claimed = false;
    return claimed;
}

void edge_sneak_enable(const Scaffold& scaffold, EdgeSneak& edge) {
    edge.sneak_timer.reset();
    edge.sneak_delay = scaffold.sneak_delay();
}

void edge_sneak_tick(const Scaffold& scaffold, const sdk::actor::View& player, EdgeSneak& edge) {
    if (scaffold.pitch_check() && player.pitch < scaffold.pitch()) {
        rotation_claim() = false;
        return;
    }
    edge.sneak_was_down = physical(Key::sneak);
    float forward = 0.0F;
    if (physical(Key::back)) {
        forward -= 1.0F;
    }
    if (physical(Key::forward)) {
        forward += 1.0F;
    }
    bool should_sneak = false;
    if (forward <= 0.0F && player.on_ground && clear_below(player, 0.2F)) {
        should_sneak = true;
        rotation_claim() = true;
    }
    if (rotation_claim() && (forward > 0.0F || (!should_sneak && edge.sneak_timer.passed(500.0)))) {
        rotation_claim() = false;
    }
    bool skip_timer_reset = false;
    if (!should_sneak && !edge.sneak_timer.passed(edge.sneak_delay) && edge.sneak_delay > 30.0) {
        should_sneak = true;
        skip_timer_reset = true;
    }
    if (scaffold.prevent_double_shift() && edge.sneak_was_down) {
        press(Key::sneak, true);
    } else if (should_sneak && player.on_ground) {
        if (!player.sneaking) {
            edge.sneak_delay = scaffold.sneak_delay();
        }
        press(Key::sneak, true);
        if (!skip_timer_reset) {
            edge.sneak_timer.reset();
        }
    } else if (!edge.sneak_was_down) {
        press(Key::sneak, false);
    }
}

double angular_distance(double first, double second) {
    const double direct = std::abs(first - second);
    const double wrapped = std::abs(360.0 - first + second);
    return direct <= wrapped ? direct : wrapped;
}

}
