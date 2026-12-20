#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/clutch/Clutch.hpp"
#include "engine/hook/authInput/AuthInput.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "modules/misc/clutch/Ladder.hpp"
#include "modules/misc/clutch/Planner.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "rendering/ui/Notification.hpp"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

namespace bigtittes::engine::hook::impl::clutch {
namespace {

using namespace logic::clutch;
namespace block_in = logic::block_in;
using client::feature::impl::misc::Clutch;
using logic::scaffold::Key;
using logic::scaffold::Timer;
using sdk::actor::kHotbarSlots;
using sdk::actor::View;
using Clock = std::chrono::steady_clock;
using namespace sdk::entity::component;

constexpr auto kTick = std::chrono::milliseconds(50);
// what the clutch picks first when several block stacks are in the hotbar
constexpr std::string_view kPreferredNames[]{"wool",      "stone",     "planks",  "red_sandstone",
                                             "terracotta", "end_stone", "obsidian"};
// a placed block that turns back into air within this long was refused by the server
constexpr auto kPlacementWatch = std::chrono::milliseconds(1000);

struct Placed {
    Pos pos;
    Clock::time_point at;
    bool confirmed = false;
};

struct State {
    bool active = false;
    Planner planner;
    std::optional<Path> path;
    std::optional<Target> place_target;
    std::optional<LadderPlan> ladder_plan;
    bool ladder_assist = false;
    float ladder_fall_before = 0.0F;
    std::string last_ladder_failure;
    int previous_slot = -1;
    int move_delay_ticks = 0;
    int return_delay_ticks = 0;
    int reset_angle_delay_ticks = 0;
    // the aim on screen is the angle reset, finishing it forgets the saved angle
    bool resetting = false;
    Timer fail_timer;
    Timer land_timer;
    Timer staircase_timer;
    bool previous_jump = false;
    int ground_stuck_ticks = 0;
    std::string pending_fail;
    int pending_fail_ticks = 0;
    Keys input;
    std::optional<Keys> pending_input;
    bool pending_input_apply = false;
    bool owns_input = false;
    bool placement_rejected = false;
    std::vector<Placed> placed;
    std::uint32_t knockbacks = 0;
    Clock::time_point ticked_at{};
    Clock::time_point turned_at{};
};

State state;
std::atomic<bool> teleported{false};

Clutch* module() {
    return client::feature::Manager::instance().enabled<Clutch>();
}

int floor_of(double value) {
    return static_cast<int>(std::floor(value));
}

bool is_ladder(const sdk::actor::HeldItem& item) {
    return item.block && item.count > 0 && item.name.find("ladder") != std::string::npos;
}

bool valid_block(const Clutch& clutch, const sdk::actor::HeldItem& item, int slot) {
    if (!item.block || item.count <= 0) {
        return false;
    }
    return !clutch.blacklist() || !sdk::actor::item_matches(item, slot + 1, clutch.blacklisted());
}

bool preferred(const sdk::actor::HeldItem& item) {
    return std::any_of(std::begin(kPreferredNames), std::end(kPreferredNames), [&](std::string_view name) {
        return item.name.find(name) != std::string::npos;
    });
}

bool have_block(const Clutch& clutch, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    if (clutch.held_whitelist()) {
        sdk::actor::HeldItem held;
        const int slot = sdk::actor::selected_slot(actor_ref);
        return sdk::actor::held_item(actor_ref, held) && sdk::actor::item_matches(held, slot + 1, clutch.whitelisted()) &&
            valid_block(clutch, held, slot) && !(clutch.auto_ladder() && is_ladder(held));
    }
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!sdk::actor::hotbar_item(actor_ref, slot, item) || !item.block || item.count <= 0) {
            continue;
        }
        if (clutch.auto_ladder() && is_ladder(item)) {
            continue;
        }
        if (valid_block(clutch, item, slot) || preferred(item)) {
            return true;
        }
    }
    return false;
}

int count_blocks(const Clutch& clutch, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    if (clutch.held_whitelist()) {
        sdk::actor::HeldItem held;
        const int slot = sdk::actor::selected_slot(actor_ref);
        if (!sdk::actor::held_item(actor_ref, held) || !sdk::actor::item_matches(held, slot + 1, clutch.whitelisted()) ||
            !valid_block(clutch, held, slot) || (clutch.auto_ladder() && is_ladder(held))) {
            return 0;
        }
        return held.count;
    }
    int count = 0;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!sdk::actor::hotbar_item(actor_ref, slot, item) || !item.block || item.count <= 0) {
            continue;
        }
        if (clutch.auto_ladder() && is_ladder(item)) {
            continue;
        }
        if (valid_block(clutch, item, slot) || preferred(item)) {
            count += item.count;
        }
    }
    return count;
}

int ladder_slot(sdk::Actor actor) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (sdk::actor::hotbar_item(actor, slot, item) && is_ladder(item)) {
            return slot;
        }
    }
    return -1;
}

int best_block_slot(const Clutch& clutch, std::uintptr_t actor) {
    std::vector<int> valid;
    std::array<sdk::actor::HeldItem, kHotbarSlots> items{};
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (!sdk::actor::hotbar_item(sdk::Actor::from_address(actor), slot, items[slot]) || !valid_block(clutch, items[slot], slot)) {
            continue;
        }
        if (clutch.auto_ladder() && is_ladder(items[slot])) {
            continue;
        }
        valid.push_back(slot);
    }
    for (const std::string_view name : kPreferredNames) {
        for (const int slot : valid) {
            if (items[slot].name.find(name) != std::string::npos) {
                return slot;
            }
        }
    }
    return valid.empty() ? -1 : valid.front();
}

Body body_of(const View& player) {
    Body body;
    body.x = player.x;
    body.y = player.y;
    body.z = player.z;
    for (int axis = 0; axis < 3; ++axis) {
        body.motion[axis] = player.motion[axis];
    }
    body.yaw = player.yaw;
    body.pitch = player.pitch;
    body.on_ground = player.on_ground;
    body.sprinting = sdk::actor::has_flag(player.actor, sdk::actor::flag::sprinting);
    const double width = player.high[0] - player.low[0];
    const double height = player.high[1] - player.low[1];
    if (width > 0.1 && width < 2.0) {
        body.half_width = width / 2.0;
    }
    if (height > 0.5 && height < 3.0) {
        body.height = height;
    }
    body.eye_height = sdk::actor::kEyeHeight;
    return body;
}

std::vector<Box> other_entities(std::uintptr_t actor) {
    std::vector<Box> boxes;
    std::uint32_t self = 0;
    if (!sdk::entity::read_bytes(actor + kContextIdentifier, &self, sizeof(self))) {
        return boxes;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(actor, targets);
    for (std::size_t index = 0; index < count; ++index) {
        if (targets[index].identifier == self) {
            continue;
        }
        boxes.push_back({{targets[index].low[0], targets[index].low[1], targets[index].low[2]},
                         {targets[index].high[0], targets[index].high[1], targets[index].high[2]}});
    }
    return boxes;
}

Keys physical_keys() {
    using logic::scaffold::physical;
    return {physical(Key::forward), physical(Key::back),  physical(Key::left),
            physical(Key::right),   physical(Key::jump),  physical(Key::sneak)};
}

Settings settings_of(const Clutch& clutch) {
    Settings settings;
    settings.on_void = clutch.on_void();
    settings.on_lethal_fall = clutch.on_lethal_fall();
    settings.on_more_than = clutch.on_more_than_x_blocks();
    settings.blocks = clutch.blocks();
    settings.speed = clutch.speed();
    settings.silent_aim = clutch.silent_aim();
    settings.limit_blocks = clutch.limit_blocks();
    settings.max_blocks = clutch.max_blocks();
    return settings;
}

// one failed fall retries its plan every tick, so a notification only goes out once per few seconds
constexpr double kFailCooldownMs = 4000.0;

void show_fail(std::string text) {
    static Timer shown;
    static bool any = false;
    if (any && !shown.passed(kFailCooldownMs)) {
        return;
    }
    any = true;
    shown.reset();
    rendering::ui::notification::push(rendering::ui::notification::Kind::alert, "Clutch Failed", std::move(text), 3.5F);
}

void queue_fail(const Clutch& clutch, std::string text) {
    state.pending_fail = std::move(text);
    if (state.pending_fail_ticks == 0) {
        state.pending_fail_ticks = std::min(3, std::max(1, static_cast<int>(clutch.fail_delay()) / 50));
    }
}

void tick_fail_delay() {
    if (state.pending_fail_ticks > 0 && --state.pending_fail_ticks == 0 && !state.pending_fail.empty()) {
        show_fail(state.pending_fail);
        state.pending_fail.clear();
    }
}

void release_input() {
    if (state.owns_input) {
        logic::scaffold::restore_physical_input();
        state.owns_input = false;
    }
}

void apply_movement(bool jump) {
    const Keys& keys = state.pending_input ? *state.pending_input : state.input;
    logic::scaffold::press(Key::forward, keys.forward);
    logic::scaffold::press(Key::back, keys.back);
    logic::scaffold::press(Key::left, keys.left);
    logic::scaffold::press(Key::right, keys.right);
    logic::scaffold::press(Key::jump, jump);
    state.owns_input = true;
}

// puts the view back where it was before the clutch, or just lets go of the aim
void reset_rotation(const Clutch& clutch, const View& player) {
    Planner& planner = state.planner;
    if (clutch.reset_angle() && planner.saved_yaw != -999.0 && planner.aim && !state.resetting) {
        const float yaw_delta = logic::wrap_degrees(player.yaw - static_cast<float>(planner.saved_yaw));
        Aim reset;
        reset.yaw = player.yaw;
        reset.pitch = player.pitch;
        reset.set_target(player.yaw - yaw_delta, static_cast<float>(planner.saved_pitch));
        reset.speed = std::max(yaw_delta / 90.0F * 5.0F, 1.0F);
        reset.linear = true;
        planner.aim = reset;
        state.resetting = true;
        return;
    }
    if (!state.resetting) {
        planner.aim.reset();
    }
}

void reset_clutch(const Clutch& clutch, const View& player) {
    state.path.reset();
    state.place_target.reset();
    state.ladder_plan.reset();
    state.ladder_assist = false;
    state.return_delay_ticks = static_cast<int>(std::round(clutch.return_delay()));
    if (state.planner.aim) {
        reset_rotation(clutch, player);
    }
}

void reset_state(const Clutch* clutch) {
    Planner& planner = state.planner;
    if (state.pending_input_apply) {
        state.pending_input.reset();
        state.pending_input_apply = false;
    }
    if (state.path) {
        if (planner.knockback_ticks <= 0) {
            planner.taking_knockback = false;
            planner.forcing_counter_motion = false;
        }
        if (clutch != nullptr && planner.forcing_counter_motion && !planner.taking_knockback &&
            clutch->clutch_move_delay_max() > 0.0) {
            state.input = {};
            apply_movement(false);
            planner.forcing_counter_motion = false;
            state.move_delay_ticks = static_cast<int>(std::round(clutch->clutch_move_delay()));
        } else {
            release_input();
        }
        if (clutch != nullptr) {
            state.return_delay_ticks = static_cast<int>(std::round(clutch->return_delay()));
            state.reset_angle_delay_ticks = static_cast<int>(std::round(clutch->reset_angle_delay()));
        }
        state.land_timer.reset();
    }
    state.path.reset();
    state.place_target.reset();
    state.ladder_plan.reset();
    state.ladder_assist = false;
    planner.graph_map.clear();
    planner.forcing_counter_motion = false;
    planner.counter_motion = false;
}

void tick_slot_and_reset(const Clutch& clutch, const View& player) {
    if (state.path) {
        return;
    }
    if (state.move_delay_ticks-- >= 0) {
        if (state.move_delay_ticks <= 0) {
            release_input();
            state.move_delay_ticks = -1;
        } else {
            logic::scaffold::release_movement_keys();
            state.owns_input = true;
        }
    }
    if (clutch.return_to_last_slot() && state.previous_slot != -1 && state.return_delay_ticks-- <= 0) {
        logic::scaffold::select_slot(player.actor.address(), state.previous_slot);
        state.previous_slot = -1;
    }
    if (state.reset_angle_delay_ticks >= 0) {
        if (state.reset_angle_delay_ticks-- <= 0) {
            reset_rotation(clutch, player);
        } else if (state.planner.aim && !state.planner.aim->complete()) {
            state.planner.aim->speed = static_cast<float>(clutch.speed()) / static_cast<float>(state.reset_angle_delay_ticks);
        }
    }
}

bool select_block_slot(const Clutch& clutch, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    const int slot = state.place_target && state.place_target->ladder ? ladder_slot(actor_ref) : best_block_slot(clutch, actor);
    if (slot == -1) {
        return false;
    }
    if (state.previous_slot == -1) {
        state.previous_slot = sdk::actor::selected_slot(actor_ref);
    }
    logic::scaffold::select_slot(actor, slot);
    return true;
}

// the look ray (the server-side one for a silent aim) lands where the target wants clicking
bool looking_at_target(World& world, const Clutch& clutch, const View& player) {
    if (!state.place_target) {
        return false;
    }
    const Pos placed = state.place_target->placed();
    const Box box = body_of(player).box();
    if (box.high[0] > placed.x && box.low[0] < placed.x + 1.0 && box.high[1] > placed.y && box.low[1] < placed.y + 1.0 &&
        box.high[2] > placed.z && box.low[2] < placed.z + 1.0) {
        return false;
    }
    block_in::Hit hit;
    if (clutch.silent_aim() && state.planner.aim) {
        hit = trace(world, world.eye(), state.planner.aim->yaw, state.planner.aim->pitch, kReach);
    } else {
        logic::scaffold::Hit game;
        if (!logic::scaffold::game_hit(player.actor.address(), game) || !game.block) {
            return false;
        }
        hit = {true, {game.x, game.y, game.z}, game.face, {game.point[0], game.point[1], game.point[2]}};
    }
    return hit_places(hit, *state.place_target);
}

// blocks the server put back to air right after we placed them
void watch_placements(World& world) {
    const auto now = Clock::now();
    std::erase_if(state.placed, [&](const Placed& placed) {
        return now - placed.at > kPlacementWatch;
    });
    for (Placed& placed : state.placed) {
        if (!world.replaceable(placed.pos)) {
            placed.confirmed = true;
        } else if (placed.confirmed && state.path && state.path->placement && state.path->placement->contains(placed.pos)) {
            state.placement_rejected = true;
            state.planner.reject_placement(placed.pos);
            placed.confirmed = false;
        }
    }
}

// advances to the next click whose block is still free
void advance_target(World& world, float current_yaw) {
    Planner& planner = state.planner;
    Path& path = *state.path;
    state.place_target.reset();
    auto& pending = path.placement->pending;
    if (!pending.empty()) {
        pending.pop_front();
    }
    while (path.placement && !path.placement->pending.empty()) {
        const Target candidate = path.placement->pending.front();
        const Pos block = candidate.placed();
        if (world.replaceable(block)) {
            if (world.space_clear(block)) {
                state.place_target = candidate;
                break;
            }
            path.fail("Entity blocking placement");
            break;
        }
        path.hit_vector.reset();
        path.placement->pending.pop_front();
    }
    if (!state.place_target && planner.forcing_counter_motion && planner.aim) {
        const float target_yaw = planner.taking_knockback ? planner.original_yaw : planner.place_yaw;
        const float yaw_distance = std::abs(logic::wrap_degrees(target_yaw - current_yaw));
        planner.aim->speed = yaw_distance / kSpeedScale / 3.0F;
        planner.aim->set_target(target_yaw, planner.aim->target_pitch);
    }
}

void tick_ladder_catch(const Clutch& clutch, const View& player, World& world) {
    if (!state.ladder_plan) {
        reset_state(&clutch);
        return;
    }
    const std::string& feet = world.name({floor_of(player.x), floor_of(player.y), floor_of(player.z)});
    const bool on_ladder = feet.find("ladder") != std::string::npos;
    const float fall_distance = sdk::actor::fall_distance(player.actor);
    if (on_ladder && (fall_distance <= 0.5F || fall_distance + 0.05F < state.ladder_fall_before)) {
        reset_state(&clutch);
        return;
    }
    state.ladder_fall_before = fall_distance;
    if (!on_ladder && player.y < state.ladder_plan->ladder.y - 0.5) {
        queue_fail(clutch, "Missed the ladder!");
        reset_state(&clutch);
        return;
    }
    if (player.y <= kWorldBottom) {
        queue_fail(clutch, "Fell below the world");
        reset_state(&clutch);
    }
}

// nothing solid under any corner of the box once this tick's motion (twice, for a margin) has moved it
bool leaving_edge(World& world, const View& player) {
    const double dx = player.motion[0] * 2.0;
    const double dz = player.motion[2] * 2.0;
    if (std::hypot(dx, dz) < 0.05) {
        return false;
    }
    const int below = floor_of(player.y - 0.5);
    for (const double x : {player.low[0] + dx, player.high[0] + dx}) {
        for (const double z : {player.low[2] + dz, player.high[2] + dz}) {
            if (world.solid({floor_of(x), below, floor_of(z)})) {
                return false;
            }
        }
    }
    return true;
}

// tries to find a clutch (or a ladder catch) for the fall that's starting
void start_clutch(Clutch& clutch, const View& player, World& world, const Settings& settings, bool have_blocks, bool have_ladder) {
    Planner& planner = state.planner;
    const Body live = body_of(player);
    planner.recently_clutched = !state.land_timer.passed(250.0);
    std::optional<Path> path = have_blocks ? planner.compute_path(world, settings, live) : std::nullopt;
    const std::optional<std::string> platform_failure = path ? path->failure : std::nullopt;
    bool ladder_failed = false;
    if ((!path || path->failed()) && clutch.auto_ladder() && have_ladder && !state.ladder_plan) {
        planner.place_yaw = planner.saved_yaw != -999.0 ? static_cast<float>(planner.saved_yaw) : player.yaw;
        auto plan = find_ladder_plan(planner, world, live, physical_keys(), state.last_ladder_failure);
        if (plan && clutch.limit_blocks() && plan->path.pending_count() > clutch.max_blocks()) {
            state.last_ladder_failure = "Ladder rescue requires " + std::to_string(plan->path.pending_count()) +
                " blocks (max: " + std::to_string(clutch.max_blocks()) + ")";
            plan.reset();
        }
        if (plan) {
            state.last_ladder_failure.clear();
            state.ladder_plan = std::move(plan);
            state.ladder_assist = false;
            state.ladder_fall_before = sdk::actor::fall_distance(player.actor);
            path = state.ladder_plan->path;
        } else {
            ladder_failed = true;
        }
    }
    if (path && !path->failed()) {
        state.input = planner.counter_motion ? Keys{true, false, false, false, false, false} : planner.graph;
        state.pending_fail.clear();
        state.pending_fail_ticks = 0;
        state.ground_stuck_ticks = 0;
        state.reset_angle_delay_ticks = 0;
        state.move_delay_ticks = 0;
        state.return_delay_ticks = 0;
        state.path = std::move(path);
        state.resetting = false;
        logic::scaffold::release_click();
        if (!clutch.silent_aim()) {
            if (planner.saved_yaw == -999.0) {
                planner.saved_yaw = player.yaw;
                planner.saved_pitch = player.pitch;
            }
        } else {
            planner.saved_yaw = -999.0;
        }
        return;
    }
    std::string failure;
    if (ladder_failed) {
        failure = !state.last_ladder_failure.empty() ? state.last_ladder_failure : platform_failure.value_or("");
    } else if (!path) {
        if (!planner.graph_map.empty()) {
            failure = "Could not find a clutch path!";
        }
    } else {
        failure = path->failure.value_or("Could not find a clutch path!");
    }
    if (!failure.empty()) {
        queue_fail(clutch, failure);
    }
    release_input();
    state.input = {};
    state.ladder_plan.reset();
    state.last_ladder_failure.clear();
    state.path.reset();
    state.fail_timer.reset();
}

// the per-tick brain: plans a clutch when a fall needs one, then places its blocks
void pre_tick(Clutch& clutch, const View& player, World& world) {
    Planner& planner = state.planner;
    const Settings settings = settings_of(clutch);
    if (teleported.exchange(false) && state.path && state.path->placement) {
        show_fail("Server teleported you!");
        reset_clutch(clutch, player);
    }
    const std::uint32_t knockbacks = sdk::actor::local_knockbacks();
    if (knockbacks != state.knockbacks) {
        state.knockbacks = knockbacks;
        planner.taking_knockback = true;
        planner.knockback_ticks = 4;
        reset_clutch(clutch, player);
    }
    watch_placements(world);
    if (state.placement_rejected) {
        show_fail("Server rejected block placement!");
        reset_clutch(clutch, player);
        state.placement_rejected = false;
    }
    tick_slot_and_reset(clutch, player);
    if (player.on_ground && player.motion[1] <= 0.0F) {
        planner.fall_target_y = player.y;
    }
    planner.graph = physical_keys();
    if (state.ladder_assist) {
        tick_ladder_catch(clutch, player, world);
        return;
    }
    if (state.pending_input_apply) {
        planner.graph.forward = state.pending_input->forward;
        planner.graph.back = state.pending_input->back;
        planner.graph.left = state.pending_input->left;
        planner.graph.right = state.pending_input->right;
        state.pending_input.reset();
        state.pending_input_apply = false;
    }
    planner.graph.forward = logic::scaffold::physical(Key::forward);
    const std::string& feet = world.name({floor_of(player.x), floor_of(player.y), floor_of(player.z)});
    Status status;
    if (const auto health = sdk::actor::attribute(player.actor, sdk::actor::Attribute::health)) {
        status.health = health->current;
    }
    status.in_liquid = sdk::actor::in_liquid(player.actor);
    status.on_ladder = feet.find("ladder") != std::string::npos || feet.find("vine") != std::string::npos;
    const bool have_blocks = have_block(clutch, player.actor.address());
    const bool have_ladder = clutch.auto_ladder() && ladder_slot(player.actor) != -1;
    if (sdk::actor::is_flying() || status.in_liquid || (!have_blocks && !have_ladder) ||
        (!settings.on_void && !settings.on_lethal_fall && !settings.on_more_than)) {
        reset_state(&clutch);
        return;
    }
    const bool jump_held = logic::scaffold::physical(Key::jump);
    const Body live = body_of(player);
    if (state.path) {
        if (player.on_ground) {
            const bool would_leave = planner.leaves_target(world, live, planner.graph, *state.path);
            if (++state.ground_stuck_ticks >= 5 || !would_leave) {
                reset_state(&clutch);
            }
        } else {
            state.ground_stuck_ticks = 0;
        }
    }
    if (clutch.allow_staircase_up()) {
        if (jump_held) {
            // a second jump soon after the last one queues a staircase up
            if (!state.previous_jump && !state.staircase_timer.passed(500.0)) {
                planner.staircase_queued = true;
            }
        } else if (state.previous_jump) {
            if (planner.staircase_queued) {
                planner.staircase_queued = false;
            } else {
                state.staircase_timer.reset();
            }
        }
        state.previous_jump = jump_held;
    } else {
        state.previous_jump = false;
        planner.staircase_queued = false;
    }
    if (state.path) {
        if (player.y < state.path->start.y) {
            reset_state(&clutch);
        } else {
            const double target_x = state.path->target.x + 0.5;
            const double target_z = state.path->target.z + 0.5;
            const double current = std::hypot(player.x - target_x, player.z - target_z);
            const double previous = std::hypot(player.x - player.motion[0] - target_x, player.z - player.motion[2] - target_z);
            if (current > previous && current > 1.2 && !player.on_ground) {
                reset_state(&clutch);
            }
        }
    }
    const bool moving = player.motion[0] != 0.0F || player.motion[1] != 0.0F || player.motion[2] != 0.0F;
    if (moving && !state.path) {
        // planning the tick before the feet leave the edge buys the turn one more tick than waiting to fall
        status.leaving_edge = player.on_ground && !logic::scaffold::physical(Key::sneak) && leaving_edge(world, player);
        const bool falling_or_rising = !player.on_ground || player.motion[1] >= 0.0F || status.leaving_edge;
        if (falling_or_rising && !status.on_ladder && state.fail_timer.passed(clutch.fail_delay()) &&
            planner.fall_triggered(world, settings, live, status)) {
            start_clutch(clutch, player, world, settings, have_blocks, have_ladder);
            state.previous_jump = jump_held;
        }
    }
    tick_fail_delay();
    if (!state.path) {
        reset_state(&clutch);
        return;
    }
    state.place_target.reset();
    if (state.path->placement) {
        state.place_target = planner.resolve_target(*state.path, world, false);
        if (!state.place_target && state.path->placement) {
            state.path->fail("Failed to find a place target");
        }
    } else if (!planner.forcing_counter_motion || planner.taking_knockback) {
        reset_state(&clutch);
        return;
    }
    if (state.place_target && select_block_slot(clutch, player.actor.address())) {
        const float current_yaw = planner.aim ? planner.aim->yaw : player.yaw;
        if (looking_at_target(world, clutch, player)) {
            const Target& target = *state.place_target;
            if (logic::scaffold::build_block(player.actor.address(), target.support.x, target.support.y, target.support.z,
                                             target.facing == block_in::kNoFacing ? block_in::kUp : target.facing)) {
                state.placed.push_back({target.placed(), Clock::now()});
                if (state.path->placement) {
                    advance_target(world, current_yaw);
                }
            }
        }
    }
    if (state.ladder_plan && !state.ladder_assist && state.path && state.path->placement &&
        state.path->placement->pending.empty() && !state.path->failed()) {
        state.ladder_assist = true;
        state.ladder_fall_before = sdk::actor::fall_distance(player.actor);
    }
}

// after the move: lines the aim up with the click the player will reach next
void post_tick(Clutch& clutch, const View& player, World& world) {
    Planner& planner = state.planner;
    if (planner.knockback_ticks > 0) {
        --planner.knockback_ticks;
    }
    if (state.path && planner.knockback_ticks == 0 && planner.forcing_counter_motion && planner.taking_knockback) {
        planner.place_yaw = planner.original_yaw;
    }
    if (!state.path || !state.path->placement || !state.place_target) {
        return;
    }
    const Settings settings = settings_of(clutch);
    const Body live = body_of(player);
    const float yaw = planner.aim ? planner.aim->yaw : player.yaw;
    const float pitch = planner.aim ? planner.aim->pitch : player.pitch;
    const int ticks = planner.simulate_placement_tick(world, settings, *state.path, *state.place_target, live,
                                                      physical_keys(), yaw, pitch);
    if (state.path->hit_vector) {
        planner.aim = planner.build_aim(settings, live, *state.path->hit_vector, state.place_target->hit_point,
                                        planner.aim, ticks);
        state.resetting = false;
    }
}

// the movement keys for the tick: steering into the ladder, or the held keys turned to keep walking the clutch yaw
void apply_inputs(const Clutch& clutch, const View& player) {
    Planner& planner = state.planner;
    if (state.ladder_assist && state.ladder_plan) {
        const Keys keys = centering(body_of(player), state.ladder_plan->catch_x, state.ladder_plan->catch_z);
        state.pending_input = keys;
        apply_movement(false);
        logic::scaffold::press(Key::sneak, false);
        state.pending_input.reset();
        return;
    }
    if (!state.path) {
        return;
    }
    if (planner.aim && !clutch.silent_aim()) {
        if (const auto strafe = planner.strafe_state(player.yaw, planner.place_yaw, state.input.forward,
                                                     state.input.back, state.input.left, state.input.right)) {
            state.pending_input_apply = true;
            state.pending_input = strafe->corrected;
        }
    }
    apply_movement(planner.forcing_counter_motion && !planner.taking_knockback ? false : planner.graph.jump);
}

void tick(Clutch& clutch, const View& player) {
    World world(player.actor.address(), {player.x, player.y, player.z},
                {{player.low[0], player.low[1], player.low[2]}, {player.high[0], player.high[1], player.high[2]}},
                sdk::actor::kEyeHeight, other_entities(player.actor.address()));
    pre_tick(clutch, player, world);
    post_tick(clutch, player, world);
    apply_inputs(clutch, player);
    clutch.set_block_count(state.path ? state.path->pending_count() : count_blocks(clutch, player.actor.address()),
                           state.path.has_value());
}

void finish(std::uintptr_t actor) {
    if (state.previous_slot != -1 && actor != 0) {
        logic::scaffold::select_slot(actor, state.previous_slot);
    }
    release_input();
    if (actor != 0) {
        logic::scaffold::apply_input(sdk::actor::move_input_state(sdk::Actor::from_address(actor)));
    }
    state = State{};
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto actor = local_player_ref.address();
    Clutch* clutch = module();
    if (clutch == nullptr || actor == 0) {
        if (state.active) {
            finish(actor);
        }
        return;
    }
    View player;
    if (!sdk::actor::read_view(player_actor, player)) {
        return;
    }
    if (!state.active) {
        state = State{};
        state.active = true;
        state.knockbacks = sdk::actor::local_knockbacks();
    }
    const auto now = Clock::now();
    const float elapsed = state.turned_at == Clock::time_point{}
        ? 0.0F
        : std::min(std::chrono::duration<float>(now - state.turned_at).count(), 0.1F);
    state.turned_at = now;
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        tick(*clutch, player);
    }
    Planner& planner = state.planner;
    if (planner.aim) {
        // a visible aim turns from wherever the view is now, the mouse included
        if (!clutch->silent_aim() || state.resetting) {
            planner.aim->yaw = player.yaw;
            planner.aim->pitch = player.pitch;
        }
        planner.aim->step(elapsed / 0.05F);
        if (!clutch->silent_aim() || state.resetting) {
            if (delta != nullptr) {
                delta[1] += logic::wrap_degrees(planner.aim->yaw - player.yaw);
                delta[0] -= planner.aim->pitch - player.pitch;
            }
        }
        if (state.resetting && planner.aim->complete()) {
            planner.aim.reset();
            planner.saved_yaw = -999.0;
            state.resetting = false;
        }
    }
    if (state.owns_input) {
        logic::scaffold::apply_input(sdk::actor::move_input_state(player_actor));
    }
}

// a silent aim only turns the rotation the server is told about
void on_write(std::uintptr_t packet) {
    Clutch* clutch = module();
    if (!local_player::on_game_thread() || !state.active || clutch == nullptr || !clutch->silent_aim() ||
        state.resetting || !state.planner.aim || !state.path) {
        return;
    }
    const float rotation[2]{std::clamp(state.planner.aim->pitch, -90.0F, 90.0F), state.planner.aim->yaw};
    sdk::entity::write_bytes(packet + auth_input::rotation, rotation, sizeof(rotation));
    sdk::entity::write_bytes(packet + auth_input::head_yaw, &rotation[1], sizeof(rotation[1]));
}

bool on_receive(int id, std::uintptr_t packet) {
    if (id == packet_receive::move_player && packet_receive::targets_local(packet)) {
        teleported.store(true);
    }
    return false;
}

void install() {
    local_player::listen_turn(&on_turn);
    auth_input::listen_write(&on_write);
    packet_receive::listen_receive(&on_receive);
}

void remove() {
    if (state.active) {
        state = State{};
        logic::scaffold::restore_physical_input();
    }
}

}

const Registration registration{install, nullptr, remove};

}
