#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/autoAnchor/AutoAnchor.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/rotation/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "modules/misc/blockIn/Placement.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/world/Block.hpp"
#include "platform/Input.hpp"
#include "rendering/ui/Notification.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::auto_anchor {
namespace {

using client::feature::impl::misc::AutoAnchor;
using Clock = std::chrono::steady_clock;
using Vec3 = std::array<double, 3>;

using sdk::actor::kHotbarSlots;
// the game's survival pick range
constexpr double kReach = 5.6;
using sdk::actor::kEyeHeight;
constexpr int kMaxPlaceRetries = 4;
// the game refusing the anchor this often in a row means the spot is taken; stop aiming at it
constexpr int kMaxRefusedPlacements = 2;
constexpr int kMaxFindRetries = 20;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr auto kTick = std::chrono::milliseconds(50);
// the aim counts as arrived this close to its point
constexpr float kAimSettled = 1.0F;
// a step that never gets anywhere (aim stuck on an unreachable point) gives up after this
constexpr auto kPhaseTimeout = std::chrono::milliseconds(3000);
// Bedrock faces: down, up, north, south, west, east
constexpr int kFaceOffsets[6][3]{{0, -1, 0}, {0, 1, 0}, {0, 0, -1}, {0, 0, 1}, {-1, 0, 0}, {1, 0, 0}};

enum class Phase {
    idle,
    finding_items,
    placing_anchor,
    waiting_for_anchor,
    placing_shield,
    charging_anchor,
    swapping_to_explosion_item,
    detonating_anchor,
    finish,
};

struct Cell {
    int x = 0;
    int y = 0;
    int z = 0;
    bool operator==(const Cell&) const = default;
};

struct State {
    bool running = false;
    Phase phase = Phase::finding_items;
    int anchor_slot = -1;
    int glowstone_slot = -1;
    int explosion_slot = -1;
    int previous_slot = -1;
    int retries = 0;
    int wait_retries = 0;
    int charge_retries = 0;
    bool anchor_placed = false;
    bool own_anchor = false;
    std::optional<Cell> base;
    // where the look first met the base block, always inside reach
    Vec3 base_point{};
    int hit_face = -1;
    std::optional<Cell> anchor;
    std::optional<Cell> shield;
    std::optional<Cell> shield_support;
    int shield_face = -1;
    bool shield_started = false;
    bool shield_placed = false;
    int shield_wait = 0;
    int blocks_placed = 0;
    bool protecting = false;
    std::optional<rotation::Turn> turn;
    Clock::time_point timer{};
    double action_delay = 0.0;
    bool use_was_held = false;
    Clock::time_point ticked_at{};
    Phase timed_phase = Phase::idle;
    Clock::time_point phase_since{};
};

std::mutex state_mutex;
State state;

AutoAnchor* module() {
    return client::feature::Manager::instance().enabled<AutoAnchor>();
}

std::string block_name(std::uintptr_t player, const Cell& cell) {
    return sdk::world::bare_block_name(sdk::world::block_at(sdk::LocalPlayer::from_address(player), cell.x, cell.y, cell.z));
}

bool is_anchor_block(std::uintptr_t player, const Cell& cell) {
    return block_name(player, cell).find("respawn_anchor") != std::string::npos;
}

// air, liquids and the like: a block can go here
bool replaceable(std::uintptr_t player, const Cell& cell) {
    const std::string name = block_name(player, cell);
    return name.empty() || name == "air" || name.find("water") != std::string::npos ||
        name.find("lava") != std::string::npos || !sdk::world::is_solid(name);
}

bool solid(std::uintptr_t player, const Cell& cell) {
    return sdk::world::solid_at(sdk::LocalPlayer::from_address(player), cell.x, cell.y, cell.z);
}

Cell offset(const Cell& cell, int face) {
    return {cell.x + kFaceOffsets[face][0], cell.y + kFaceOffsets[face][1], cell.z + kFaceOffsets[face][2]};
}

Vec3 center_of(const Cell& cell) {
    return {cell.x + 0.5, cell.y + 0.5, cell.z + 0.5};
}

Vec3 top_center_of(const Cell& cell) {
    return {cell.x + 0.5, cell.y + 1.0, cell.z + 0.5};
}

Vec3 face_center(const Cell& cell, int face) {
    return {cell.x + 0.5 + kFaceOffsets[face][0] * 0.5, cell.y + 0.5 + kFaceOffsets[face][1] * 0.5,
            cell.z + 0.5 + kFaceOffsets[face][2] * 0.5};
}

Vec3 eye_of(const sdk::actor::View& view) {
    return {view.x, view.y + kEyeHeight, view.z};
}

void angles_to(const Vec3& from, const Vec3& to, float& yaw, float& pitch) {
    const double dx = to[0] - from[0];
    const double dy = to[1] - from[1];
    const double dz = to[2] - from[2];
    yaw = static_cast<float>(std::atan2(-dx, dz) * kRadians);
    pitch = static_cast<float>(-std::atan2(dy, std::hypot(dx, dz)) * kRadians);
}

// a segment against a unit block: does it pass through
bool segment_hits_cell(const Vec3& from, const Vec3& to, const Cell& cell) {
    double enter = 0.0;
    double leave = 1.0;
    const double low[3]{static_cast<double>(cell.x), static_cast<double>(cell.y), static_cast<double>(cell.z)};
    for (int axis = 0; axis < 3; ++axis) {
        const double direction = to[axis] - from[axis];
        if (std::abs(direction) < 1.0e-9) {
            if (from[axis] < low[axis] || from[axis] > low[axis] + 1.0) {
                return false;
            }
            continue;
        }
        double first = (low[axis] - from[axis]) / direction;
        double second = (low[axis] + 1.0 - from[axis]) / direction;
        if (first > second) {
            std::swap(first, second);
        }
        enter = std::max(enter, first);
        leave = std::min(leave, second);
        if (enter > leave) {
            return false;
        }
    }
    return true;
}

// where the module looks: its silent look while it holds one, the view otherwise
void current_look(const sdk::actor::View& view, float& yaw, float& pitch) {
    if (state.turn && state.turn->silent) {
        yaw = state.turn->current_yaw;
        pitch = state.turn->current_pitch;
        return;
    }
    yaw = view.yaw;
    pitch = view.pitch;
}

logic::scaffold::Hit normal_ray(const sdk::actor::View& view) {
    float yaw = 0.0F;
    float pitch = 0.0F;
    current_look(view, yaw, pitch);
    return logic::scaffold::raycast(view, yaw, pitch, kReach);
}

bool looking_at_respawn_anchor(std::uintptr_t player, const sdk::actor::View& view) {
    const auto hit = normal_ray(view);
    return hit.block && is_anchor_block(player, {hit.x, hit.y, hit.z});
}

bool looking_at_selected_anchor(std::uintptr_t player, const sdk::actor::View& view) {
    const auto hit = normal_ray(view);
    return hit.block && state.anchor && Cell{hit.x, hit.y, hit.z} == *state.anchor &&
        is_anchor_block(player, *state.anchor);
}

bool looking_at_anchor(const sdk::actor::View& view) {
    const auto hit = normal_ray(view);
    if (!hit.block || !state.base || state.hit_face == -1) {
        return false;
    }
    const Cell cell{hit.x, hit.y, hit.z};
    return cell == *state.base || (state.anchor && cell == *state.anchor);
}

int find_hotbar_slot(sdk::Actor player, std::string_view fragment) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(player, slot, item) && item.name.find(fragment) != std::string::npos) {
            return slot;
        }
    }
    return -1;
}

int find_explosion_slot(const AutoAnchor& anchor, std::uintptr_t player) {
    if (anchor.explosion_item_whitelist()) {
        for (int slot = 0; slot < kHotbarSlots; ++slot) {
            sdk::actor::HeldItem item;
            if (sdk::actor::hotbar_item(sdk::Actor::from_address(player), slot, item) && !item.name.empty() &&
                sdk::actor::item_matches(item, slot + 1, anchor.explosion_items())) {
                return slot;
            }
        }
    }
    return state.anchor_slot;
}

void reset_action_timer(const AutoAnchor& anchor) {
    state.timer = Clock::now();
    state.action_delay = anchor.delay();
}

bool timer_elapsed() {
    return std::chrono::duration<double, std::milli>(Clock::now() - state.timer).count() >= state.action_delay;
}

void aim_at(const AutoAnchor& anchor, const sdk::actor::View& view, const Vec3& point) {
    if (!anchor.aim_assist()) {
        return;
    }
    if (!state.turn) {
        state.turn = rotation::start(view, anchor.silent_aim());
    }
    // re-aimed from the eye on every update, like the reference's point controller
    state.turn->has_point = true;
    std::copy(point.begin(), point.end(), state.turn->point);
    angles_to(eye_of(view), point, state.turn->target_yaw, state.turn->target_pitch);
    state.turn->speed = anchor.aim_speed();
    state.turn->tolerance = 0.0F;
    state.turn->acceleration = rotation::Acceleration::angle_based;
    state.turn->clamp_to_remaining = true;
}

void release_rotation() {
    state.turn.reset();
    silent_rotation::release(&state);
}

// clicks wait for the aim to get there: a silent look still turning would click whatever it passes over
bool aim_settled(const AutoAnchor& anchor, const sdk::actor::View& view) {
    if (!anchor.aim_assist()) {
        return true;
    }
    if (!state.turn) {
        return false;
    }
    float yaw = 0.0F;
    float pitch = 0.0F;
    rotation::look(*state.turn, view, yaw, pitch);
    // the angle between the two look directions: looking almost straight down, a big yaw gap is no gap at all
    const auto direction = [](float yaw_degrees, float pitch_degrees, double* out) {
        const double yaw_radians = yaw_degrees / kRadians;
        const double pitch_radians = pitch_degrees / kRadians;
        out[0] = -std::sin(yaw_radians) * std::cos(pitch_radians);
        out[1] = -std::sin(pitch_radians);
        out[2] = std::cos(yaw_radians) * std::cos(pitch_radians);
    };
    double current[3]{};
    double wanted[3]{};
    direction(yaw, pitch, current);
    direction(state.turn->target_yaw, state.turn->target_pitch, wanted);
    const double dot = std::clamp(current[0] * wanted[0] + current[1] * wanted[1] + current[2] * wanted[2], -1.0, 1.0);
    return std::acos(dot) * kRadians <= kAimSettled;
}

// the item in hand first: a use in the same instant as the slot change lands on the old item
bool hold_slot(sdk::Actor player, int slot) {
    if (sdk::actor::selected_slot(player) == slot) {
        return true;
    }
    sdk::actor::select_slot(player, slot);
    return false;
}

// a right click on whatever block the look is on, through the game's own block use (places, charges, detonates)
// false when the game turned the click down; `placed_into` gets the cell a placement goes to
bool right_click(std::uintptr_t player, const sdk::actor::View& view, Cell* placed_into = nullptr) {
    const auto hit = normal_ray(view);
    if (hit.block && hit.face >= 0) {
        if (placed_into != nullptr) {
            *placed_into = offset({hit.x, hit.y, hit.z}, hit.face);
        }
        return logic::scaffold::build_block(player, hit.x, hit.y, hit.z, hit.face);
    }
    return false;
}

// the anchor point closest to where we look that a ray from the eye reaches first, past any obstruction
std::optional<Vec3> find_best_anchor_face(std::uintptr_t player, const sdk::actor::View& view,
                                          const std::optional<Cell>& obstruction) {
    if (!state.anchor) {
        return std::nullopt;
    }
    const Cell& anchor = *state.anchor;
    const double x = anchor.x;
    const double y = anchor.y;
    const double z = anchor.z;
    const Vec3 candidates[]{
        {x + 0.5, y + 1.0, z + 0.5},  {x + 0.5, y, z + 0.5},        {x, y + 0.5, z + 0.5},
        {x + 1.0, y + 0.5, z + 0.5},  {x + 0.5, y + 0.5, z},        {x + 0.5, y + 0.5, z + 1.0},
        {x + 0.25, y + 1.0, z + 0.5}, {x + 0.75, y + 1.0, z + 0.5}, {x, y + 0.25, z + 0.5},
        {x + 1.0, y + 0.75, z + 0.5}, {x + 0.5, y + 0.25, z},       {x + 0.5, y + 0.75, z + 1.0},
        {x + 0.25, y, z + 0.5},       {x + 0.75, y, z + 0.5},
    };
    const Vec3 eye = eye_of(view);
    std::optional<Vec3> best;
    double best_distance = std::numeric_limits<double>::max();
    for (const Vec3& candidate : candidates) {
        if (obstruction && segment_hits_cell(eye, candidate, *obstruction)) {
            continue;
        }
        if (std::hypot(candidate[0] - eye[0], candidate[1] - eye[1], candidate[2] - eye[2]) <= 1.0e-4) {
            continue;
        }
        float yaw = 0.0F;
        float pitch = 0.0F;
        angles_to(eye, candidate, yaw, pitch);
        const auto hit = logic::scaffold::raycast(view, yaw, pitch, kReach);
        if (!hit.block || Cell{hit.x, hit.y, hit.z} != anchor) {
            continue;
        }
        const float yaw_delta = static_cast<float>(logic::wrap_degrees(yaw - view.yaw));
        const float pitch_delta = pitch - view.pitch;
        const double distance = std::sqrt(yaw_delta * yaw_delta + pitch_delta * pitch_delta);
        if (distance < best_distance) {
            best_distance = distance;
            best = candidate;
        }
    }
    return best;
}

// the middle of the face we looked at, or the point we looked at when the middle is out of reach (a block right at the
// edge of reach)
Vec3 base_aim_point(const sdk::actor::View& view) {
    const Vec3 center = face_center(*state.base, state.hit_face);
    const Vec3 eye = eye_of(view);
    const double distance = std::hypot(center[0] - eye[0], center[1] - eye[1], center[2] - eye[2]);
    return distance < kReach - 0.1 ? center : state.base_point;
}

Vec3 anchor_aim_point(std::uintptr_t player, const sdk::actor::View& view) {
    if (!state.anchor) {
        return top_center_of(*state.base);
    }
    if (const auto point = find_best_anchor_face(player, view, state.shield)) {
        return *point;
    }
    return center_of(*state.anchor);
}

// ---- safe anchor ----

bool anchor_fully_visible(const Vec3& eye, const Cell& obstruction) {
    const Cell& anchor = *state.anchor;
    const double x = anchor.x;
    const double y = anchor.y;
    const double z = anchor.z;
    const Vec3 samples[]{{x + 0.5, y + 0.5, z + 0.5}, {x + 0.5, y + 1.0, z + 0.5}, {x + 0.5, y, z + 0.5},
                         {x, y + 0.5, z + 0.5},       {x + 1.0, y + 0.5, z + 0.5}, {x + 0.5, y + 0.5, z},
                         {x + 0.5, y + 0.5, z + 1.0}};
    for (const Vec3& sample : samples) {
        if (!segment_hits_cell(eye, sample, obstruction)) {
            return false;
        }
    }
    return true;
}

template <typename Obstructed>
double visibility_ratio(const sdk::actor::View& view, Obstructed obstructs) {
    const double low[3]{view.low[0], view.low[1], view.low[2]};
    const double high[3]{view.high[0], view.high[1], view.high[2]};
    const double x_step = 1.0 / ((high[0] - low[0]) * 2.0 + 1.0);
    const double y_step = 1.0 / ((high[1] - low[1]) * 2.0 + 1.0);
    const double z_step = 1.0 / ((high[2] - low[2]) * 2.0 + 1.0);
    if (x_step <= 0.0 || y_step <= 0.0 || z_step <= 0.0) {
        return 0.0;
    }
    const double x_offset = (1.0 - std::floor(1.0 / x_step) * x_step) / 2.0;
    const double z_offset = (1.0 - std::floor(1.0 / z_step) * z_step) / 2.0;
    int obstructed = 0;
    int total = 0;
    for (double fx = 0.0; fx <= 1.0; fx += x_step) {
        for (double fy = 0.0; fy <= 1.0; fy += y_step) {
            for (double fz = 0.0; fz <= 1.0; fz += z_step) {
                const Vec3 sample{low[0] + (high[0] - low[0]) * fx + x_offset, low[1] + (high[1] - low[1]) * fy,
                                  low[2] + (high[2] - low[2]) * fz + z_offset};
                if (obstructs(sample)) {
                    ++obstructed;
                }
                ++total;
            }
        }
    }
    return total > 0 ? 1.0 - static_cast<double>(obstructed) / total : 1.0;
}

double estimated_damage(std::uintptr_t player, const sdk::actor::View& view) {
    namespace blocks = logic::block_in;
    constexpr double kBlastDiameter = 10.0;
    const Vec3 origin = center_of(*state.anchor);
    const double distance = std::hypot(origin[0] - view.x, origin[1] - view.y, origin[2] - view.z);
    if (distance > kBlastDiameter) return 0.0;
    double exposure = 1.0;
    if (sdk::world::player_region(sdk::LocalPlayer::from_address(player)) != 0) {
        blocks::World world(player, {view.x, view.y, view.z},
            {{view.low[0], view.low[1], view.low[2]}, {view.high[0], view.high[1], view.high[2]}}, kEyeHeight, {});
        // Trace outward so the anchor's own cell is skipped.
        exposure = visibility_ratio(view, [&](const Vec3& sample) {
            const auto hit = world.raycast({origin[0], origin[1], origin[2]}, {sample[0], sample[1], sample[2]});
            return hit.block && !world.name(hit.pos).empty() && world.solid(hit.pos);
        });
    }
    const double impact = (1.0 - distance / kBlastDiameter) * exposure;
    return std::ceil((impact * impact + impact) * 0.5 * 7.0 * kBlastDiameter + 1.0);
}

bool safe_to_detonate(const AutoAnchor& anchor, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    const double damage = estimated_damage(player, view);
    const auto health = sdk::actor::attribute(player_ref, sdk::actor::Attribute::health);
    const auto absorption = sdk::actor::attribute(player_ref, sdk::actor::Attribute::absorption);
    return health && damage <= anchor.damage_limit() &&
        damage < health->current + (absorption ? absorption->current : 0.0F);
}

// a solid neighbour to place the shield block against, and the face of it to click
bool find_adjacent_support(std::uintptr_t player, const Cell& candidate, Cell& support, int& face) {
    // each neighbour's face that points back at the candidate
    static constexpr int kTowardCandidate[6]{1, 0, 3, 2, 5, 4};
    for (int index = 0; index < 6; ++index) {
        const Cell neighbour = offset(candidate, index);
        if (!solid(player, neighbour) || replaceable(player, neighbour)) {
            continue;
        }
        support = neighbour;
        face = kTowardCandidate[index];
        return true;
    }
    return false;
}

bool placement_space_clear(std::uintptr_t player, const Cell& cell) {
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    for (std::size_t index = 0; index < count; ++index) {
        const auto& target = targets[index];
        if (target.high[0] > cell.x && target.low[0] < cell.x + 1 && target.high[1] > cell.y &&
            target.low[1] < cell.y + 1 && target.high[2] > cell.z && target.low[2] < cell.z + 1) {
            return false;
        }
    }
    return true;
}

struct ShieldCandidate {
    Cell block;
    Cell support;
    int face = -1;
};

// a free cell on the line from us to the anchor that would hide us from it, against something solid
std::optional<ShieldCandidate> find_shield_candidate(std::uintptr_t player, const sdk::actor::View& view) {
    if (!state.anchor) {
        return std::nullopt;
    }
    const Vec3 eye = eye_of(view);
    const auto aim = find_best_anchor_face(player, view, std::nullopt);
    if (!aim) {
        return std::nullopt;
    }
    const double delta[3]{(*aim)[0] - view.x, (*aim)[1] - view.y, (*aim)[2] - view.z};
    const double distance = std::sqrt(delta[0] * delta[0] + delta[1] * delta[1] + delta[2] * delta[2]);
    if (distance < 1.5) {
        return std::nullopt;
    }
    std::vector<Cell> cells;
    for (double along = 0.8; along < distance - 0.5; along += 0.4) {
        const Cell cell{static_cast<int>(std::floor(view.x + delta[0] / distance * along)),
                        static_cast<int>(std::floor(view.y + delta[1] / distance * along)),
                        static_cast<int>(std::floor(view.z + delta[2] / distance * along))};
        if (cell == *state.anchor || std::find(cells.begin(), cells.end(), cell) != cells.end()) {
            continue;
        }
        cells.push_back(cell);
    }
    std::optional<ShieldCandidate> best;
    float best_ratio = 0.0F;
    for (const Cell& cell : cells) {
        if (!replaceable(player, cell) || !placement_space_clear(player, cell)) {
            continue;
        }
        if (view.high[0] > cell.x && view.low[0] < cell.x + 1 && view.high[1] > cell.y && view.low[1] < cell.y + 1 &&
            view.high[2] > cell.z && view.low[2] < cell.z + 1) {
            continue;
        }
        Cell support;
        int face = -1;
        if (!find_adjacent_support(player, cell, support, face) || anchor_fully_visible(eye, cell)) {
            continue;
        }
        const auto visible = find_best_anchor_face(player, view, cell);
        if (!visible) {
            continue;
        }
        const auto origin = center_of(*state.anchor);
        const float ratio = static_cast<float>(1.0 - visibility_ratio(view, [&](const Vec3& sample) {
            return segment_hits_cell(origin, sample, cell);
        }));
        if (ratio >= 0.15F) {
            return ShieldCandidate{cell, support, face};
        }
        if (ratio > best_ratio) {
            best_ratio = ratio;
            best = ShieldCandidate{cell, support, face};
        }
    }
    return best;
}

void to_charging(const AutoAnchor& anchor) {
    state.phase = Phase::charging_anchor;
    reset_action_timer(anchor);
    state.retries = 0;
}

Phase next_charge_phase(const AutoAnchor& anchor) {
    if (anchor.only_own() && !state.own_anchor) return Phase::finish;
    return anchor.safe_anchor() && anchor.detonate() ? Phase::placing_shield : Phase::charging_anchor;
}

int find_cover_slot(const AutoAnchor& anchor, std::uintptr_t player) {
    const auto allowed = anchor.safe_blocks();
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(sdk::Actor::from_address(player), slot, item) && item.block && sdk::world::is_solid(item.name) &&
            item.count > (slot == state.glowstone_slot ? 1 : 0) &&
            sdk::actor::item_matches(item, slot + 1, allowed)) return slot;
    }
    return -1;
}

void place_shield(const AutoAnchor& anchor, std::uintptr_t player, const sdk::actor::View& view) {
    if (!state.shield_started) {
        const double damage = estimated_damage(player, view);
        if (damage > anchor.reduction_target() &&
            (damage >= anchor.protect_at() || damage > anchor.damage_limit())) state.protecting = true;
        if (!state.protecting || damage <= anchor.reduction_target() ||
            state.blocks_placed >= anchor.maximum_blocks() || find_cover_slot(anchor, player) < 0) {
            to_charging(anchor);
            return;
        }
        const auto candidate = find_shield_candidate(player, view);
        if (!candidate) {
            to_charging(anchor);
            return;
        }
        state.shield_started = true;
        state.shield = candidate->block;
        state.shield_support = candidate->support;
        state.shield_face = candidate->face;
        state.shield_placed = false;
        state.shield_wait = 0;
        state.timer = Clock::now();
        state.action_delay = anchor.safe_placement_delay();
    }
    if (!state.shield || !state.shield_support || state.shield_face == -1) {
        to_charging(anchor);
        return;
    }
    aim_at(anchor, view, face_center(*state.shield_support, state.shield_face));
    if (!timer_elapsed()) {
        return;
    }
    if (!state.shield_placed) {
        const int cover = find_cover_slot(anchor, player);
        if (cover < 0) {
            to_charging(anchor);
            return;
        }
        if (!aim_settled(anchor, view) || !hold_slot(sdk::Actor::from_address(player), cover)) {
            return;
        }
        // we may have walked into the spot while the aim got there; the game refuses a block inside us
        const Cell& cell = *state.shield;
        if (!replaceable(player, cell) ||
            (view.high[0] > cell.x && view.low[0] < cell.x + 1 && view.high[1] > cell.y && view.low[1] < cell.y + 1 &&
             view.high[2] > cell.z && view.low[2] < cell.z + 1)) {
            to_charging(anchor);
            return;
        }
        // against the support's face, not whatever the look lands on: the anchor sits right behind it
        if (!logic::scaffold::build_block(player, state.shield_support->x, state.shield_support->y,
                                          state.shield_support->z, state.shield_face)) {
            to_charging(anchor);
            return;
        }
        state.shield_placed = true;
        return;
    }
    if (replaceable(player, *state.shield)) {
        if (++state.shield_wait > kMaxPlaceRetries) {
            to_charging(anchor);
        }
        return;
    }
    ++state.blocks_placed;
    state.shield_started = false;
    state.phase_since = Clock::now();
}

void reset_state() {
    const bool running = state.running;
    const bool use_was_held = state.use_was_held;
    state = State{};
    state.running = running;
    state.use_was_held = use_was_held;
}

// back to the slot we came from; On place waits for the next anchor, On bind is done
bool finish_sequence(const AutoAnchor& anchor, std::uintptr_t player) {
    release_rotation();
    if (state.previous_slot != -1) {
        sdk::actor::select_slot(sdk::Actor::from_address(player), state.previous_slot);
        state.previous_slot = -1;
    }
    if (anchor.on_place()) {
        reset_state();
        state.phase = Phase::idle;
        return true;
    }
    return false;
}

void notify_missing(std::string_view item) {
    rendering::ui::notification::push(rendering::ui::notification::Kind::warning, "AutoAnchor",
                                      std::string(item) + " not in hotbar", 3.0F);
}

// false once the module should switch itself off
bool game_tick(const AutoAnchor& anchor, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (state.phase == Phase::idle) {
        return anchor.on_place();
    }
    if (!anchor.aim_assist() && state.turn) {
        release_rotation();
    }
    if (anchor.aim_assist() && anchor.silent_aim() && silent_rotation::held_by_other(&state)) {
        return true;
    }
    if (state.phase != state.timed_phase) {
        state.timed_phase = state.phase;
        state.phase_since = Clock::now();
    } else if (Clock::now() - state.phase_since > kPhaseTimeout) {
        state.phase = Phase::finish;
    }
    switch (state.phase) {
    case Phase::finding_items: {
        state.anchor_slot = find_hotbar_slot(player_ref, "respawn_anchor");
        state.glowstone_slot = find_hotbar_slot(player_ref, "glowstone");
        const bool need_anchor = state.anchor_slot == -1 && !looking_at_respawn_anchor(player, view);
        if (need_anchor || state.glowstone_slot == -1) {
            if (need_anchor) {
                notify_missing("Respawn anchor");
            }
            if (state.glowstone_slot == -1) {
                notify_missing("Glowstone");
            }
            return false;
        }
        state.previous_slot = sdk::actor::selected_slot(player_ref);
        if (state.anchor_slot == -1) state.anchor_slot = state.previous_slot;
        state.phase = Phase::placing_anchor;
        break;
    }
    case Phase::placing_anchor: {
        if (!state.anchor || !state.base || state.hit_face == -1) {
            if (looking_at_respawn_anchor(player, view)) {
                const auto hit = normal_ray(view);
                state.base = state.anchor = Cell{hit.x, hit.y, hit.z};
                state.hit_face = hit.face;
                state.phase = next_charge_phase(anchor);
                reset_action_timer(anchor);
                state.retries = 0;
                break;
            }
            const auto hit = logic::scaffold::raycast(view, view.yaw, view.pitch, kReach);
            if (!hit.block || hit.face < 0) {
                if (++state.retries > kMaxFindRetries) {
                    state.phase = Phase::finish;
                }
                break;
            }
            state.base = Cell{hit.x, hit.y, hit.z};
            state.base_point = {hit.point[0], hit.point[1], hit.point[2]};
            state.hit_face = hit.face;
            state.anchor = offset(*state.base, hit.face);
            state.retries = 0;
        }
        // the middle of the face we were looking at: aiming at the top of a block whose side we clicked would put the
        // anchor on top of it, away from where it's expected
        aim_at(anchor, view, base_aim_point(view));
        if (!state.anchor_placed && !looking_at_anchor(view)) {
            if (aim_settled(anchor, view) && ++state.retries > kMaxFindRetries) {
                state.phase = Phase::finish;
            }
            break;
        }
        if (!state.anchor_placed) {
            if (!hold_slot(player_ref, state.anchor_slot)) {
                break;
            }
            // a refused placement never shows up, no point waiting for it: counts as a failed try right away
            Cell placed_into;
            if (!right_click(player, view, &placed_into)) {
                if (++state.charge_retries > kMaxRefusedPlacements) {
                    state.phase = Phase::finish;
                }
                break;
            }
            // wherever the click actually put it is where we wait for it
            state.anchor = placed_into;
            state.anchor_placed = true;
            state.wait_retries = 0;
            break;
        }
        if (!is_anchor_block(player, *state.anchor)) {
            if (++state.wait_retries <= kMaxPlaceRetries) {
                break;
            }
            state.anchor_placed = false;
            state.wait_retries = 0;
            if (++state.charge_retries > kMaxPlaceRetries) {
                state.phase = Phase::finish;
            }
            break;
        }
        state.anchor_placed = false;
        state.own_anchor = true;
        state.wait_retries = 0;
        state.charge_retries = 0;
        state.phase = next_charge_phase(anchor);
        reset_action_timer(anchor);
        state.retries = 0;
        break;
    }
    case Phase::waiting_for_anchor: {
        if (state.anchor && is_anchor_block(player, *state.anchor)) {
            state.own_anchor = true;
            state.phase = next_charge_phase(anchor);
            reset_action_timer(anchor);
            state.retries = 0;
            break;
        }
        if (const auto hit = normal_ray(view); !anchor.only_own() && hit.block &&
            is_anchor_block(player, {hit.x, hit.y, hit.z})) {
            state.anchor = Cell{hit.x, hit.y, hit.z};
            state.phase = next_charge_phase(anchor);
            reset_action_timer(anchor);
            state.retries = 0;
            break;
        }
        if (++state.wait_retries > kMaxPlaceRetries) {
            return finish_sequence(anchor, player);
        }
        break;
    }
    case Phase::placing_shield:
        place_shield(anchor, player, view);
        break;
    case Phase::charging_anchor:
        aim_at(anchor, view, anchor_aim_point(player, view));
        if (!timer_elapsed()) {
            break;
        }
        // clicks as soon as the look is on the anchor; a miss only counts once the aim has stopped moving
        if (!looking_at_selected_anchor(player, view)) {
            if (aim_settled(anchor, view) && ++state.retries > kMaxPlaceRetries) {
                state.phase = Phase::finish;
            }
            break;
        }
        if (!hold_slot(player_ref, state.glowstone_slot)) {
            break;
        }
        if (!right_click(player, view) && ++state.charge_retries <= kMaxRefusedPlacements) break;
        state.phase = !anchor.detonate() || state.charge_retries > kMaxRefusedPlacements
            ? Phase::finish : Phase::swapping_to_explosion_item;
        reset_action_timer(anchor);
        state.retries = 0;
        break;
    case Phase::swapping_to_explosion_item:
        aim_at(anchor, view, anchor_aim_point(player, view));
        if (!timer_elapsed()) {
            break;
        }
        // clicks as soon as the look is on the anchor; a miss only counts once the aim has stopped moving
        if (!looking_at_selected_anchor(player, view)) {
            if (aim_settled(anchor, view) && ++state.retries > kMaxPlaceRetries) {
                state.phase = Phase::finish;
            }
            break;
        }
        state.explosion_slot = find_explosion_slot(anchor, player);
        if (state.explosion_slot == state.glowstone_slot || state.explosion_slot < 0) {
            state.phase = Phase::finish;
            break;
        }
        sdk::actor::select_slot(player_ref, state.explosion_slot);
        state.phase = Phase::detonating_anchor;
        reset_action_timer(anchor);
        state.retries = 0;
        break;
    case Phase::detonating_anchor:
        aim_at(anchor, view, anchor_aim_point(player, view));
        if (!timer_elapsed()) {
            break;
        }
        // clicks as soon as the look is on the anchor; a miss only counts once the aim has stopped moving
        if (!looking_at_selected_anchor(player, view)) {
            if (aim_settled(anchor, view) && ++state.retries > kMaxPlaceRetries) {
                state.phase = Phase::finish;
            }
            break;
        }
        if (!hold_slot(player_ref, state.explosion_slot)) {
            break;
        }
        if (!anchor.detonate() || (anchor.only_own() && !state.own_anchor) ||
            (anchor.safe_anchor() && !safe_to_detonate(anchor, player, view))) {
            state.phase = Phase::finish;
            break;
        }
        right_click(player, view);
        state.phase = Phase::finish;
        break;
    case Phase::finish:
        return finish_sequence(anchor, player);
    case Phase::idle:
        break;
    }
    return true;
}

// On place: our own right click with an anchor in hand on a block starts the charge and detonation
void watch_own_placement(const AutoAnchor& anchor, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    const bool held = platform::input::held(platform::input::Action::use);
    const bool pressed = held && !state.use_was_held;
    state.use_was_held = held;
    if (!pressed || !anchor.on_place() || state.phase != Phase::idle) {
        return;
    }
    sdk::actor::HeldItem item;
    if (!sdk::actor::held_item(player_ref, item) || item.name.find("respawn_anchor") == std::string::npos) {
        return;
    }
    const auto hit = normal_ray(view);
    if (!hit.block || hit.face < 0) {
        return;
    }
    state.glowstone_slot = find_hotbar_slot(player_ref, "glowstone");
    if (state.glowstone_slot == -1) {
        notify_missing("Glowstone");
        return;
    }
    state.anchor_slot = sdk::actor::selected_slot(player_ref);
    state.base = Cell{hit.x, hit.y, hit.z};
    state.hit_face = hit.face;
    state.anchor = offset(*state.base, hit.face);
    if (is_anchor_block(player, *state.anchor)) {
        state.anchor.reset();
        return;
    }
    state.previous_slot = state.anchor_slot;
    state.phase = Phase::waiting_for_anchor;
    state.retries = 0;
    state.wait_retries = 0;
}

void stop(std::uintptr_t player) {
    release_rotation();
    if (player != 0 && state.previous_slot != -1) {
        sdk::actor::select_slot(sdk::Actor::from_address(player), state.previous_slot);
    }
    state = State{};
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player = local_player_ref.address();
    AutoAnchor* anchor = module();
    std::lock_guard lock(state_mutex);
    if (anchor == nullptr || player == 0) {
        if (state.running) {
            stop(player);
        }
        return;
    }
    sdk::actor::View view;
    if (!sdk::actor::read_view(sdk::as_actor(local_player_ref), view)) {
        return;
    }
    if (!state.running) {
        state = State{};
        state.running = true;
        state.use_was_held = platform::input::held(platform::input::Action::use);
        state.phase = anchor->on_place() ? Phase::idle : Phase::finding_items;
    }
    watch_own_placement(*anchor, player, view);
    const auto now = Clock::now();
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        if (!game_tick(*anchor, player, view)) {
            stop(player);
            anchor->set_enabled(false);
            return;
        }
    }
    if (state.turn) {
        rotation::step(*state.turn, view, delta, &state);
    }
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    stop(0);
}

}

const Registration registration{install, nullptr, remove};

}
