#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/autoMace/AutoMace.hpp"
#include "modules/combat/reach/Reach.hpp"
#include "engine/hook/gameMode/Attack.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/Local.hpp"
#include "engine/sdk/actor/Movement.hpp"
#include "engine/sdk/actor/MoveInput.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"
#include "rendering/ui/Notification.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <mutex>
#include <optional>
#include <random>
#include <string>
#include <vector>

namespace bigtittes::engine::hook::impl::auto_mace {
namespace {

using client::feature::impl::combat::AutoMace;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uintptr_t kPreviousPosition = 12;
constexpr std::uintptr_t kDelta = 24;
constexpr std::uint32_t kWasInWater = sdk::entity::type_hash("WasInWaterFlagComponent");
// bedrock enchantment ids
constexpr int kDensity = 39;
constexpr int kBreach = 40;

constexpr int kPredictionTicks = 20;
constexpr int kMaxAimImpactTick = 6;
constexpr int kMinElytraImpactTick = 3;
constexpr int kElytraExitTimeoutTicks = 8;
constexpr double kReachMargin = 0.9;
constexpr float kSmashFall = 1.5F;
constexpr float kVanillaReach = 3.0F;
using sdk::actor::kEyeHeight;
using sdk::actor::kHotbarSlots;
constexpr int kWorldBottom = -64;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr auto kTick = std::chrono::milliseconds(50);

// the aim controller: its step is speed * 0.25 mouse counts of 0.15 degrees, 50 updates a tick
constexpr float kMaxAnglePerTick = 12.0F;
constexpr float kRotationUpdatesPerTick = 1.875F;
constexpr double kMinHorizontalDistance = 0.35;

enum class ElytraFlight { idle, waiting_for_glide_end, aborted_this_flight };

struct Controller {
    bool silent = false;
    float current_yaw = 0.0F;
    float current_pitch = 0.0F;
    float target_yaw = 0.0F;
    float target_pitch = 0.0F;
    float speed = 1.0F;
    bool committed = false;
};

struct Prediction {
    bool valid = false;
    int tick = 0;
    double source[3]{};
    double aim[3]{};
};

struct State {
    Clock::time_point ticked_at{};
    Clock::time_point frame_at{};
    Clock::time_point input_at{};
    Clock::time_point attacked_at{};
    long long tick = 0;
    bool physical_was_down = false;

    std::optional<Controller> controller;
    std::uint32_t aim_target = 0;
    Prediction prediction;
    bool directly_reachable = false;

    bool release_pending = false;
    bool weapon_swap_active = false;
    bool stun_slam_followup_pending = false;
    // the axe hit a cancelled click owes, sent from the axe slot next tick
    bool axe_attack_pending = false;
    // the mace hit that finishes a swap, sent next tick once the slot change is out
    bool mace_attack_pending = false;
    int original_slot = -1;
    int mace_slot = -1;
    std::uint32_t target = 0;
    long long original_attack_tick = -1;
    int weapon_swap_ticks = 0;

    int armor_original_slot = -1;
    int armor_target_slot = -1;
    int armor_swap_ticks = 0;
    bool armor_swap_to_elytra = false;
    bool swapped_item_was_elytra = false;
    bool should_reequip_elytra = false;
    bool saw_downward_motion = false;
    bool use_pressed = false;
    ElytraFlight elytra_flight = ElytraFlight::idle;
    int elytra_flight_ticks = 0;
};

std::mutex state_mutex;
State state;

AutoMace* module() {
    return client::feature::Manager::instance().enabled<AutoMace>();
}

std::mt19937& engine() {
    std::mt19937& generator = logic::random_engine();
    return generator;
}

bool gliding(sdk::Actor player) {
    return sdk::actor::has_flag(player, sdk::actor::flag::gliding);
}

bool using_item(sdk::Actor player) {
    return sdk::actor::has_flag(player, sdk::actor::flag::using_item);
}

// the eye's height change since last tick, java's posY - prevPosY
double vertical_motion(sdk::Actor player) {
    float now[3]{};
    float before[3]{};
    const std::uintptr_t vector = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    if (!sdk::entity::read_floats(vector, now, 3) || !sdk::entity::read_floats(vector + kPreviousPosition, before, 3)) {
        return 0.0;
    }
    return static_cast<double>(now[1]) - before[1];
}

bool falling(sdk::Actor player) {
    return !sdk::entity::has_component(player, kOnGround) && vertical_motion(player) < 0.0;
}

// falling with enough fall behind it for the hit to smash
bool falling_for_smash(sdk::Actor player) {
    return vertical_motion(player) < 0.0 && sdk::actor::fall_distance(player) >= kSmashFall;
}

bool in_liquid(std::uintptr_t player, const sdk::actor::View& view, std::string_view liquid) {
    const std::string name = sdk::world::block_name(sdk::world::block_at(sdk::LocalPlayer::from_address(player), static_cast<int>(std::floor(view.x)),
                                                                         static_cast<int>(std::floor(view.y)),
                                                                         static_cast<int>(std::floor(view.z))));
    return name.find(liquid) != std::string::npos;
}

double mace_reach() {
    auto* reach = client::feature::Manager::instance().find<client::feature::impl::combat::Reach>();
    return reach != nullptr && reach->is_enabled() ? reach->maximum_range() : kVanillaReach;
}

bool can_operate(const AutoMace& mace, std::uintptr_t player) {
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked() || player == 0) {
        return false;
    }
    return !mace.limit_to_items() || sdk::actor::held_matches(sdk::Actor::from_address(player), mace.allowed_items());
}

bool hotbar(sdk::Actor player, int slot, sdk::actor::HeldItem& item) {
    return sdk::actor::hotbar_item(player, slot, item) && !item.name.empty();
}

bool is_mace_slot(std::uintptr_t player, int slot) {
    sdk::actor::HeldItem item;
    return slot >= 0 && slot < kHotbarSlots && hotbar(sdk::Actor::from_address(player), slot, item) && item.name == "mace";
}

bool is_axe(const sdk::actor::HeldItem& item) {
    return item.name.ends_with("_axe");
}

bool holding_axe(sdk::Actor player) {
    sdk::actor::HeldItem item;
    return sdk::actor::held_item(player, item) && is_axe(item);
}

bool has_mace_in_hotbar(std::uintptr_t player) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (is_mace_slot(player, slot)) {
            return true;
        }
    }
    return false;
}

bool configured_mace(const AutoMace& mace, std::uintptr_t player, int slot) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!is_mace_slot(player, slot)) {
        return false;
    }
    const int density = sdk::actor::enchant_level(player_ref, slot, kDensity);
    const int breach = sdk::actor::enchant_level(player_ref, slot, kBreach);
    if (mace.automatic_selection()) {
        return density > 0 || breach > 0;
    }
    return mace.density_type() ? density > 0 : mace.breach_type() && breach > 0;
}

bool has_configured_mace(const AutoMace& mace, std::uintptr_t player) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (configured_mace(mace, player, slot)) {
            return true;
        }
    }
    return false;
}

double smash_bonus_damage(float fall) {
    if (fall <= 3.0F) {
        return 4.0 * fall;
    }
    if (fall <= 8.0F) {
        return 12.0 + 2.0 * (fall - 3.0F);
    }
    return 22.0 + fall - 8.0F;
}

// the target's worn armour: defense points and toughness
void target_armor(std::uintptr_t player, std::uint32_t target, double& armor, double& toughness) {
    armor = 0.0;
    toughness = 0.0;
    for (int piece = 0; piece < 4; ++piece) {
        sdk::actor::HeldItem item;
        if (const std::uintptr_t stack = targeting::armor_stack(player, target, piece);
            stack != 0 && sdk::actor::read_stack(stack, item)) {
            armor += sdk::actor::armor_defense(item.name);
            toughness += sdk::actor::armor_toughness(item.name);
        }
    }
}

double estimate_mace_damage(std::uintptr_t player, float fall, std::uint32_t target, int density, int breach) {
    const double damage = 6.0 + smash_bonus_damage(fall) + 0.5 * density * fall;
    if (target == 0) {
        return damage;
    }
    double armor = 0.0;
    double toughness = 0.0;
    target_armor(player, target, armor, toughness);
    const double effective = std::clamp(armor - damage / (2.0 + toughness / 4.0), armor * 0.2, 20.0);
    const double reduction = std::clamp(effective / 25.0 - 0.15 * breach, 0.0, 1.0);
    return damage * (1.0 - reduction);
}

double score_automatic_mace(sdk::Actor player, int density, int breach, std::uint32_t target) {
    if (sdk::entity::has_component(player, kOnGround)) {
        return breach > 0 ? 0.0 : -1.0;
    }
    const float fall = sdk::actor::fall_distance(player);
    double score = -1.0;
    if (density > 0) {
        score = estimate_mace_damage(player.address(), fall, target, density, 0);
    }
    if (breach > 0) {
        score = std::max(score, estimate_mace_damage(player.address(), fall, target, 0, breach));
    }
    return score;
}

double score_mace(const AutoMace& mace, std::uintptr_t player, int slot, bool filter_by_enchantment,
                  std::uint32_t target) {
    const auto player_ref = sdk::Actor::from_address(player);
    if ((mace.smash_only() && !falling_for_smash(player_ref)) || !is_mace_slot(player, slot)) {
        return -1.0;
    }
    if (!filter_by_enchantment) {
        return 0.0;
    }
    const int density = sdk::actor::enchant_level(player_ref, slot, kDensity);
    const int breach = sdk::actor::enchant_level(player_ref, slot, kBreach);
    if (mace.automatic_selection()) {
        return score_automatic_mace(player_ref, density, breach, target);
    }
    if (mace.density_type() && density > 0) {
        return 0.0;
    }
    if (mace.breach_type() && breach > 0) {
        return 0.0;
    }
    return -1.0;
}

int find_best_mace_slot(const AutoMace& mace, std::uintptr_t player, std::uint32_t target, bool exclude_selected) {
    const int selected = sdk::actor::selected_slot(sdk::Actor::from_address(player));
    const bool filter = has_configured_mace(mace, player);
    int best_slot = -1;
    double best_score = -1.0;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (exclude_selected && slot == selected) {
            continue;
        }
        const double score = score_mace(mace, player, slot, filter, target);
        if (score < 0.0 || (mace.automatic_selection() && score <= best_score)) {
            continue;
        }
        best_slot = slot;
        best_score = score;
        if (!mace.automatic_selection()) {
            return slot;
        }
    }
    return best_slot;
}

bool held_mace_ready(const AutoMace& mace, std::uintptr_t player, std::uint32_t target) {
    return score_mace(mace, player, sdk::actor::selected_slot(sdk::Actor::from_address(player)), has_configured_mace(mace, player), target) >=
        0.0;
}

bool should_counter_shield(const AutoMace& mace, std::uintptr_t player, const targeting::Target& target) {
    const double chance = mace.stun_slam_chance();
    if ((!mace.stun_slam() && !mace.shield_drain()) || chance <= 0.0 ||
        (chance < 100.0 && chance <= std::uniform_real_distribution<double>(0.0, 100.0)(engine()))) {
        return false;
    }
    return target.player && sdk::actor::has_flag(sdk::Actor::from_address(player), target.identifier, sdk::actor::flag::blocking);
}

void notify(const AutoMace& mace, const char* text) {
    if (mace.notifications()) {
        rendering::ui::notification::push(rendering::ui::notification::Kind::info, "AutoMace", text);
    }
}

// ---- targets ----

const targeting::Target* find_target(std::uint32_t identifier,
                                     const std::array<targeting::Target, targeting::max_targets>& targets,
                                     std::size_t count) {
    for (std::size_t index = 0; index < count; ++index) {
        if (targets[index].identifier == identifier) {
            return &targets[index];
        }
    }
    return nullptr;
}

bool valid_target(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view,
                  const targeting::Target& target) {
    if (target.identifier == sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw) {
        return false;
    }
    const float eye[3]{static_cast<float>(view.x), static_cast<float>(view.y + kEyeHeight), static_cast<float>(view.z)};
    // feet no higher than a block above ours: a smash comes from above
    return targeting::allowed(player, target, mace.target_filter(), eye) && target.low[1] <= view.y + 1.0;
}

struct Motion {
    double x = 0.0;
    double y = 0.0;
    double z = 0.0;
    bool on_ground = false;
};

Motion target_motion(sdk::Actor player, std::uint32_t identifier) {
    Motion motion;
    const std::uintptr_t actor = sdk::actor::actor_of(player, identifier).address();
    float delta[3]{};
    if (actor != 0 &&
        sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(actor), kStateVector, kStateVectorSize) + kDelta, delta,
                                 3)) {
        motion = {delta[0], delta[1], delta[2], sdk::entity::has_component(sdk::Actor::from_address(actor), kOnGround)};
    }
    return motion;
}

double distance_to_box(const double* point, const targeting::Target& target, const double* offset) {
    double squared = 0.0;
    for (int axis = 0; axis < 3; ++axis) {
        const double closest =
            std::clamp(point[axis], target.low[axis] + offset[axis], target.high[axis] + offset[axis]);
        squared += (point[axis] - closest) * (point[axis] - closest);
    }
    return std::sqrt(squared);
}

// ---- fall simulation ----
// the reference replays the client's own movement; here it's the vanilla air step on the player's box with the held
// keys: input acceleration, gravity 0.08, drag 0.98 and 0.91 sideways, landing on the first solid block underneath

struct FallSample {
    int tick = 0;
    double eye[3]{};
    float fall_distance = 0.0F;
    bool on_ground = false;
    bool fall_flying = false;
};

// one tick of elytra flight, the vanilla glide formula
void glide_step(double* motion, float yaw, float pitch) {
    const double pitch_radians = pitch / kRadians;
    const double yaw_radians = yaw / kRadians;
    const double look[3]{-std::sin(yaw_radians) * std::cos(pitch_radians), -std::sin(pitch_radians),
                         std::cos(yaw_radians) * std::cos(pitch_radians)};
    const double horizontal_look = std::hypot(look[0], look[2]);
    const double horizontal_speed = std::hypot(motion[0], motion[2]);
    double lift = std::cos(pitch_radians);
    lift = lift * lift * std::min(1.0, std::sqrt(look[0] * look[0] + look[1] * look[1] + look[2] * look[2]) / 0.4);
    motion[1] += 0.08 * (-1.0 + lift * 0.75);
    if (motion[1] < 0.0 && horizontal_look > 0.0) {
        const double dive = motion[1] * -0.1 * lift;
        motion[0] += look[0] * dive / horizontal_look;
        motion[1] += dive;
        motion[2] += look[2] * dive / horizontal_look;
    }
    if (pitch_radians < 0.0 && horizontal_look > 0.0) {
        const double climb = horizontal_speed * -std::sin(pitch_radians) * 0.04;
        motion[0] -= look[0] * climb / horizontal_look;
        motion[1] += climb * 3.2;
        motion[2] -= look[2] * climb / horizontal_look;
    }
    if (horizontal_look > 0.0) {
        motion[0] += (look[0] / horizontal_look * horizontal_speed - motion[0]) * 0.1;
        motion[2] += (look[2] / horizontal_look * horizontal_speed - motion[2]) * 0.1;
    }
    motion[0] *= 0.99;
    motion[1] *= 0.98;
    motion[2] *= 0.99;
}

std::vector<FallSample> simulate_trajectory(sdk::Actor player, const sdk::actor::View& view,
                                            bool starts_fall_flying, int glide_ticks) {
    std::vector<FallSample> samples;
    double low[3]{view.low[0], view.low[1], view.low[2]};
    double high[3]{view.high[0], view.high[1], view.high[2]};
    double motion[3]{view.motion[0], view.motion[1], view.motion[2]};
    float input[2]{};
    (void)sdk::actor::move_direction(player, input);
    const std::uintptr_t input_state = sdk::actor::move_input_state(player);
    const bool sprinting = (sdk::actor::move_input(input_state) & sdk::actor::move_sprint) != 0;
    const double acceleration = sprinting ? 0.026 : 0.02;
    const double yaw_radians = view.yaw / kRadians;
    float fall = sdk::actor::fall_distance(player);
    bool gliding_now = starts_fall_flying;
    for (int tick = 1; tick <= kPredictionTicks; ++tick) {
        if (gliding_now) {
            if (motion[1] > -0.5 && fall > 1.0F) {
                fall = 1.0F;
            }
            if (tick > glide_ticks) {
                gliding_now = false;
            }
        }
        if (gliding_now) {
            glide_step(motion, view.yaw, view.pitch);
        } else {
            const double length = std::max(1.0, static_cast<double>(std::hypot(input[0], input[1])));
            const double strafe = input[0] / length * acceleration;
            const double forward = input[1] / length * acceleration;
            motion[0] += strafe * std::cos(yaw_radians) - forward * std::sin(yaw_radians);
            motion[2] += forward * std::cos(yaw_radians) + strafe * std::sin(yaw_radians);
        }
        bool landed = false;
        double next_low = low[1] + motion[1];
        if (motion[1] < 0.0) {
            for (int x = static_cast<int>(std::floor(low[0] + motion[0]));
                 x <= static_cast<int>(std::floor(high[0] + motion[0] - 1.0e-4)) && !landed; ++x) {
                for (int z = static_cast<int>(std::floor(low[2] + motion[2]));
                     z <= static_cast<int>(std::floor(high[2] + motion[2] - 1.0e-4)) && !landed; ++z) {
                    for (int y = static_cast<int>(std::floor(low[1])); y >= static_cast<int>(std::floor(next_low));
                         --y) {
                        if (sdk::world::solid_at(sdk::LocalPlayer::from_address(player.address()), x, y, z) && y + 1 > next_low) {
                            next_low = y + 1.0;
                            landed = true;
                            break;
                        }
                    }
                }
            }
        }
        const double moved_y = next_low - low[1];
        for (const int axis : {0, 2}) {
            low[axis] += motion[axis];
            high[axis] += motion[axis];
        }
        low[1] += moved_y;
        high[1] += moved_y;
        if (moved_y < 0.0) {
            fall += static_cast<float>(-moved_y);
        }
        if (!gliding_now) {
            motion[1] = (motion[1] - 0.08) * 0.98;
            motion[0] *= 0.91;
            motion[2] *= 0.91;
        }
        FallSample sample;
        sample.tick = tick;
        sample.eye[0] = (low[0] + high[0]) * 0.5;
        sample.eye[1] = low[1] + kEyeHeight;
        sample.eye[2] = (low[2] + high[2]) * 0.5;
        sample.fall_distance = fall;
        sample.on_ground = landed;
        sample.fall_flying = gliding_now;
        samples.push_back(sample);
        if (landed || low[1] <= kWorldBottom) {
            break;
        }
    }
    return samples;
}

Prediction find_impact(std::uintptr_t player, const std::vector<FallSample>& samples, const targeting::Target& target,
                       double reach) {
    Prediction result;
    const Motion motion = target_motion(sdk::Actor::from_address(player), target.identifier);
    for (const FallSample& sample : samples) {
        const double horizontal_ticks = std::min(sample.tick, 5);
        const double offset[3]{motion.x * horizontal_ticks,
                               motion.on_ground ? 0.0 : motion.y * std::min(sample.tick, 3),
                               motion.z * horizontal_ticks};
        const double distance = distance_to_box(sample.eye, target, offset);
        if (sample.on_ground || sample.fall_flying || distance > reach * kReachMargin ||
            sample.fall_distance <= kSmashFall) {
            continue;
        }
        result.valid = true;
        result.tick = sample.tick;
        std::copy(std::begin(sample.eye), std::end(sample.eye), std::begin(result.source));
        const double min_y = target.low[1] + offset[1];
        const double max_y = target.high[1] + offset[1];
        result.aim[0] = (target.low[0] + target.high[0]) * 0.5 + offset[0];
        result.aim[1] = min_y + (max_y - min_y) * 0.75;
        result.aim[2] = (target.low[2] + target.high[2]) * 0.5 + offset[2];
        break;
    }
    return result;
}

bool within_horizontal_range(std::uintptr_t player, const std::vector<FallSample>& samples,
                             const targeting::Target& target, double range) {
    const Motion motion = target_motion(sdk::Actor::from_address(player), target.identifier);
    for (const FallSample& sample : samples) {
        const double ticks = std::min(sample.tick, 5);
        const double closest_x =
            std::clamp(sample.eye[0], target.low[0] + motion.x * ticks, target.high[0] + motion.x * ticks);
        const double closest_z =
            std::clamp(sample.eye[2], target.low[2] + motion.z * ticks, target.high[2] + motion.z * ticks);
        if (std::hypot(sample.eye[0] - closest_x, sample.eye[2] - closest_z) <= range) {
            return true;
        }
    }
    return false;
}

// ---- rotation ----

void calculate_angles(const double* from, const double* to, float current_yaw, float& yaw, float& pitch) {
    const double dx = to[0] - from[0];
    const double dy = to[1] - from[1];
    const double dz = to[2] - from[2];
    const double horizontal = std::hypot(dx, dz);
    yaw = horizontal < kMinHorizontalDistance ? current_yaw : static_cast<float>(std::atan2(-dx, dz) * kRadians);
    pitch = std::clamp(static_cast<float>(-std::atan2(dy, std::max(horizontal, 1.0e-4)) * kRadians), -90.0F, 90.0F);
}

float maximum_speed(const sdk::actor::View& view) {
    return 75.0F + static_cast<float>(static_cast<int>((view.y + kEyeHeight) * 100.0) % 5);
}

float speed_for_angle(const sdk::actor::View& view, float angle, int ticks) {
    const float speed = angle / std::max(kRotationUpdatesPerTick * std::max(ticks, 1), 0.01F);
    return std::max(1.0F, std::min(maximum_speed(view), speed));
}

int required_ticks(float angle) {
    const int ticks = static_cast<int>(std::ceil(angle / kMaxAnglePerTick)) + 1;
    return std::max(2, std::min(4, ticks));
}

void current_rotation(const Controller& controller, const sdk::actor::View& view, float& yaw, float& pitch) {
    yaw = controller.silent ? controller.current_yaw : view.yaw;
    pitch = controller.silent ? controller.current_pitch : view.pitch;
}

void aim_point(const targeting::Target& target, double* point) {
    point[0] = (target.low[0] + target.high[0]) * 0.5;
    point[1] = target.low[1] + (target.high[1] - target.low[1]) * 0.75;
    point[2] = (target.low[2] + target.high[2]) * 0.5;
}

void freeze_rotation(Controller& controller, const sdk::actor::View& view) {
    controller.speed = 1.0F;
    current_rotation(controller, view, controller.target_yaw, controller.target_pitch);
}

// the reference's refreshTargetRotation: straight at the target once in reach, otherwise only commit to the
// predicted impact point when there are just enough ticks left to turn onto it
void refresh_target_rotation(Controller& controller, const sdk::actor::View& view, const targeting::Target& target) {
    float yaw = 0.0F;
    float pitch = 0.0F;
    current_rotation(controller, view, yaw, pitch);
    const double eye[3]{view.x, view.y + kEyeHeight, view.z};
    if (state.directly_reachable) {
        controller.committed = true;
        double point[3]{};
        aim_point(target, point);
        float target_yaw = 0.0F;
        float target_pitch = 0.0F;
        calculate_angles(eye, point, yaw, target_yaw, target_pitch);
        const float angle = std::max(std::abs(logic::wrap_degrees(target_yaw - yaw)),
                                     std::abs(logic::wrap_degrees(target_pitch - pitch)));
        controller.speed = speed_for_angle(view, angle, 1);
        controller.target_yaw = target_yaw;
        controller.target_pitch = target_pitch;
        return;
    }
    if (!state.prediction.valid) {
        controller.committed = false;
        freeze_rotation(controller, view);
        return;
    }
    float predicted_yaw = 0.0F;
    float predicted_pitch = 0.0F;
    calculate_angles(state.prediction.source, state.prediction.aim, yaw, predicted_yaw, predicted_pitch);
    const float max_error = std::max(std::abs(logic::wrap_degrees(predicted_yaw - yaw)),
                                     std::abs(logic::wrap_degrees(predicted_pitch - pitch)));
    if (controller.committed || state.prediction.tick <= required_ticks(max_error)) {
        controller.committed = true;
        controller.speed = speed_for_angle(view, max_error, state.prediction.tick - 1);
        controller.target_yaw = predicted_yaw;
        controller.target_pitch = predicted_pitch;
        return;
    }
    controller.committed = false;
    freeze_rotation(controller, view);
}

void release_rotation() {
    state.controller.reset();
    state.aim_target = 0;
    silent_rotation::release(&state);
}

// ---- crosshair ----

bool ray_box(const double* origin, const double* direction, const float* low, const float* high, double limit,
             double& enter) {
    enter = 0.0;
    double leave = limit;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-9) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return false;
            }
            continue;
        }
        double first = (low[axis] - origin[axis]) / direction[axis];
        double second = (high[axis] - origin[axis]) / direction[axis];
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

// what the look (silent while our silent aim holds it) lands on within mace reach, in front of any block
std::uint32_t crosshair_target(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view) {
    float yaw = view.yaw;
    float pitch = view.pitch;
    if (state.controller && state.controller->silent) {
        yaw = state.controller->current_yaw;
        pitch = state.controller->current_pitch;
    }
    const double reach = mace_reach();
    const double origin[3]{view.x, view.y + kEyeHeight, view.z};
    const double direction[3]{-std::sin(yaw / kRadians) * std::cos(pitch / kRadians), -std::sin(pitch / kRadians),
                              std::cos(yaw / kRadians) * std::cos(pitch / kRadians)};
    double limit = reach;
    if (const logic::scaffold::Hit block = logic::scaffold::raycast(view, yaw, pitch, reach); block.block) {
        limit = std::sqrt(std::pow(block.point[0] - origin[0], 2) + std::pow(block.point[1] - origin[1], 2) +
                          std::pow(block.point[2] - origin[2], 2));
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const std::uint32_t self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    const float eye[3]{static_cast<float>(origin[0]), static_cast<float>(origin[1]), static_cast<float>(origin[2])};
    std::uint32_t closest = 0;
    double closest_enter = limit;
    for (std::size_t index = 0; index < count; ++index) {
        double enter = 0.0;
        if (targets[index].identifier != self &&
            ray_box(origin, direction, targets[index].low, targets[index].high, limit, enter) &&
            enter <= closest_enter && targeting::allowed(player, targets[index], mace.target_filter(), eye)) {
            closest = targets[index].identifier;
            closest_enter = enter;
        }
    }
    return closest;
}

// the mace hit only needs the target's hitbox in reach, the server never checks where the look is: the closest
// valid target in reach, the crosshair's own pick first so a target in the middle of the screen always wins
std::uint32_t hit_target(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view) {
    if (const std::uint32_t aimed = crosshair_target(mace, player, view); aimed != 0 || mace.crosshair_check()) {
        return aimed;
    }
    const double reach = mace_reach();
    const double eye[3]{view.x, view.y + kEyeHeight, view.z};
    const float eye_float[3]{static_cast<float>(eye[0]), static_cast<float>(eye[1]), static_cast<float>(eye[2])};
    constexpr double kNoOffset[3]{};
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const std::uint32_t self = sdk::entity::identifier_or(sdk::Actor::from_address(player), {}).raw;
    std::uint32_t closest = 0;
    double closest_distance = reach;
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (target.identifier == self) {
            continue;
        }
        const double distance = distance_to_box(eye, target, kNoOffset);
        if (distance <= closest_distance && targeting::allowed(player, target, mace.target_filter(), eye_float)) {
            closest = target.identifier;
            closest_distance = distance;
        }
    }
    return closest;
}

// ---- attacks ----

void attack_target(sdk::Actor player, std::uint32_t target) {
    const std::uintptr_t actor = sdk::actor::actor_of(player, target).address();
    float position[3]{};
    if (actor == 0 ||
        !sdk::entity::read_floats(sdk::entity::find_component(sdk::Actor::from_address(actor), kStateVector, kStateVectorSize), position, 3)) {
        return;
    }
    sdk::actor::swing(player);
    sdk::actor::attack(player, sdk::Actor::from_address(actor), position);
    state.attacked_at = Clock::now();
}

void clear_weapon_swap() {
    state.weapon_swap_active = false;
    state.weapon_swap_ticks = 0;
    state.stun_slam_followup_pending = false;
    state.axe_attack_pending = false;
    state.mace_attack_pending = false;
    state.mace_slot = -1;
    state.original_attack_tick = -1;
    state.target = 0;
}

void abort_weapon_swap(sdk::Actor player) {
    if (player && state.original_slot != -1) {
        sdk::actor::select_slot(player, state.original_slot);
    }
    state.original_slot = -1;
    clear_weapon_swap();
}

void begin_stun_slam(sdk::Actor player, int mace_slot, std::uint32_t target) {
    state.original_slot = sdk::actor::selected_slot(player);
    state.mace_slot = mace_slot;
    state.original_attack_tick = state.tick;
    state.target = target;
    state.weapon_swap_active = true;
    state.stun_slam_followup_pending = true;
    state.weapon_swap_ticks = 0;
}

// the axe hit is out: the mace goes in hand and hits the same target right after
void complete_stun_slam_followup(sdk::Actor player) {
    if (player && is_mace_slot(player.address(), state.mace_slot)) {
        sdk::actor::select_slot(player, state.mace_slot);
        state.mace_attack_pending = true;
    }
    state.stun_slam_followup_pending = false;
    state.mace_slot = -1;
    state.original_attack_tick = -1;
}

// a click about to hit `target`: swaps the mace (or the stun slam's axe) in. true when the click must not land as it
// is; the swapped weapon then hits on the next tick, once the slot change is out
bool handle_attack(const AutoMace& mace, std::uintptr_t player, std::uint32_t target_identifier) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (state.weapon_swap_active || !can_operate(mace, player) || gliding(player_ref) || using_item(player_ref) ||
        target_identifier == 0) {
        return false;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const targeting::Target* target = find_target(target_identifier, targets, count);
    if (target == nullptr) {
        return false;
    }
    const bool counter_shield = should_counter_shield(mace, player, *target);
    if (counter_shield && mace.stun_slam()) {
        const int mace_slot = find_best_mace_slot(mace, player, target_identifier, false);
        if (mace_slot < 0) {
            return false;
        }
        if (holding_axe(player_ref)) {
            begin_stun_slam(player_ref, mace_slot, target_identifier);
            notify(mace, "Stun slam");
            return false;
        }
        if (const int axe_slot = sdk::actor::other_axe_slot(player_ref); axe_slot >= 0) {
            state.original_slot = sdk::actor::selected_slot(player_ref);
            sdk::actor::select_slot(player_ref, axe_slot);
            state.mace_slot = mace_slot;
            state.original_attack_tick = state.tick;
            state.target = target_identifier;
            state.weapon_swap_active = true;
            state.stun_slam_followup_pending = true;
            state.axe_attack_pending = true;
            state.weapon_swap_ticks = 0;
            notify(mace, "Stun slam");
            return true;
        }
    }
    const bool drain = counter_shield && mace.shield_drain();
    const int mace_slot = find_best_mace_slot(mace, player, target_identifier, !drain);
    if (mace_slot < 0) {
        return false;
    }
    state.original_slot = sdk::actor::selected_slot(player_ref);
    if (mace_slot == state.original_slot) {
        state.original_slot = -1;
        if (drain) notify(mace, "Shield drain");
        return false;
    }
    sdk::actor::select_slot(player_ref, mace_slot);
    state.weapon_swap_active = true;
    state.weapon_swap_ticks = 0;
    state.target = target_identifier;
    state.mace_attack_pending = true;
    notify(mace, drain ? "Shield drain" : "Mace equipped");
    return true;
}

bool auto_attack_ready(const AutoMace& mace, std::uintptr_t player, std::uint32_t target) {
    if (falling_for_smash(sdk::Actor::from_address(player)) &&
        (find_best_mace_slot(mace, player, target, true) >= 0 || held_mace_ready(mace, player, target))) {
        return true;
    }
    // bedrock has no attack cooldown to wait out, only the extra delay since our last hit
    const double ticks = std::max(0.0, mace.extra_delay_ticks());
    return Clock::now() - state.attacked_at >= std::chrono::duration<double, std::milli>(ticks * 50.0);
}

void update_auto_attack(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!mace.attack() || state.weapon_swap_active || state.release_pending || using_item(player_ref) || gliding(player_ref) ||
        !falling(player_ref) || Clock::now() - state.input_at < std::chrono::milliseconds(50) ||
        !can_operate(mace, player)) {
        return;
    }
    const std::uint32_t target = hit_target(mace, player, view);
    if (target == 0 || !auto_attack_ready(mace, player, target)) {
        return;
    }
    const bool held_ready = held_mace_ready(mace, player, target);
    const bool alternate_ready = find_best_mace_slot(mace, player, target, true) >= 0;
    const bool stun_slam_ready = mace.stun_slam() && find_best_mace_slot(mace, player, target, false) >= 0 &&
        sdk::actor::other_axe_slot(player_ref) >= 0;
    if (!held_ready && !alternate_ready && !stun_slam_ready) {
        return;
    }
    const bool swapped = handle_attack(mace, player, target);
    if (!swapped && (held_ready || alternate_ready || state.stun_slam_followup_pending)) {
        attack_target(player_ref, target);
        state.release_pending = true;
        // the held axe just hit: the stun slam's mace follows now
        if (state.stun_slam_followup_pending && state.target == target) {
            complete_stun_slam_followup(player_ref);
        }
    }
}

// ---- aim ----

void update_aim(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!mace.aim() || !can_operate(mace, player) || view.on_ground || gliding(player_ref) ||
        sdk::entity::has_component(player_ref, kWasInWater) || in_liquid(player, view, "lava") ||
        sdk::actor::has_flag(player_ref, sdk::actor::flag::riding) || sdk::actor::is_flying() ||
        !has_mace_in_hotbar(player)) {
        release_rotation();
        return;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    const targeting::Target* target = nullptr;
    double best_distance = 1.0e30;
    const double eye[3]{view.x, view.y + kEyeHeight, view.z};
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& candidate = targets[index];
        const double horizontal = std::hypot(candidate.position[0] - view.x, candidate.position[2] - view.z);
        const double distance =
            std::sqrt(std::pow(candidate.position[0] - eye[0], 2) + std::pow(candidate.position[1] - eye[1], 2) +
                      std::pow(candidate.position[2] - eye[2], 2));
        if (!valid_target(mace, player, view, candidate) || horizontal > mace.aim_range() ||
            distance >= best_distance) {
            continue;
        }
        target = &candidate;
        best_distance = distance;
    }
    if (target == nullptr) {
        release_rotation();
        return;
    }
    const double reach = mace_reach();
    const double no_offset[3]{};
    state.directly_reachable = falling_for_smash(player_ref) && distance_to_box(eye, *target, no_offset) <= reach;
    state.prediction = find_impact(player, simulate_trajectory(player_ref, view, false, 0), *target, reach);
    if (!((state.prediction.valid && state.prediction.tick <= kMaxAimImpactTick) || state.directly_reachable)) {
        release_rotation();
        return;
    }
    const bool silent = mace.silent_aim();
    if (silent && silent_rotation::held_by_other(&state)) {
        release_rotation();
        return;
    }
    if (!state.controller || state.controller->silent != silent) {
        Controller controller;
        controller.silent = silent;
        controller.current_yaw = view.yaw;
        controller.current_pitch = view.pitch;
        controller.target_yaw = view.yaw;
        controller.target_pitch = view.pitch;
        state.controller = controller;
    }
    state.aim_target = target->identifier;
    refresh_target_rotation(*state.controller, view, *target);
}

// a frame's share of the tick's turn: speed * 1.875 degrees a tick on each axis, never past the target
void step_rotation(const sdk::actor::View& view, float* delta) {
    const auto now = Clock::now();
    const double ticks =
        std::clamp(std::chrono::duration<double, std::milli>(now - state.frame_at).count() / 50.0, 0.0, 1.0);
    state.frame_at = now;
    if (!state.controller) {
        return;
    }
    Controller& controller = *state.controller;
    float yaw = 0.0F;
    float pitch = 0.0F;
    current_rotation(controller, view, yaw, pitch);
    const float step = static_cast<float>(controller.speed * kRotationUpdatesPerTick * ticks);
    const float yaw_error = logic::wrap_degrees(controller.target_yaw - yaw);
    const float pitch_error = controller.target_pitch - pitch;
    const float yaw_step = std::clamp(yaw_error, -step, step);
    const float pitch_step = std::clamp(pitch_error, -step, step);
    if (controller.silent) {
        controller.current_yaw = yaw + yaw_step;
        controller.current_pitch = std::clamp(pitch + pitch_step, -90.0F, 90.0F);
        (void)silent_rotation::set(&state, controller.current_yaw, controller.current_pitch, true);
        return;
    }
    if (delta != nullptr) {
        // the turn delta runs opposite to pitch
        delta[1] += yaw_step;
        delta[0] -= pitch_step;
    }
}

// ---- elytra ----

void press_use(bool down) {
    platform::input::send(platform::input::Action::use, down);
    state.use_pressed = down;
}

void clear_armor_swap() {
    state.armor_swap_ticks = 0;
    state.armor_swap_to_elytra = false;
    state.armor_target_slot = -1;
    state.armor_original_slot = -1;
}

void restore_armor_slot(sdk::Actor player) {
    if (player && state.armor_target_slot >= 0 && state.armor_original_slot >= 0 &&
        sdk::actor::selected_slot(player) == state.armor_target_slot) {
        sdk::actor::select_slot(player, state.armor_original_slot);
    }
    clear_armor_swap();
}

void reset_elytra_flight(bool clear_reequip) {
    state.elytra_flight = ElytraFlight::idle;
    state.elytra_flight_ticks = 0;
    state.swapped_item_was_elytra = false;
    if (clear_reequip) {
        state.should_reequip_elytra = false;
        state.saw_downward_motion = false;
        clear_armor_swap();
    }
}

bool armor_swap_active(bool to_elytra) {
    return state.armor_target_slot >= 0 && state.armor_swap_to_elytra == to_elytra;
}

bool is_elytra_slot(std::uintptr_t player, int slot) {
    sdk::actor::HeldItem item;
    return slot >= 0 && hotbar(sdk::Actor::from_address(player), slot, item) && item.name == "elytra";
}

int find_best_chestplate_slot(std::uintptr_t player) {
    int best_slot = -1;
    double best_score = -1.0;
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!hotbar(sdk::Actor::from_address(player), slot, item) || item.name == "elytra" || sdk::actor::armor_piece(item.name) != 1 ||
            sdk::actor::armor_defense(item.name) <= 0.0) {
            continue;
        }
        if (const double score = sdk::actor::armor_score(item.name); score > best_score) {
            best_score = score;
            best_slot = slot;
        }
    }
    return best_slot;
}

int find_elytra_slot(std::uintptr_t player) {
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        if (is_elytra_slot(player, slot)) {
            return slot;
        }
    }
    return -1;
}

bool use_claimed() {
    return platform::input::held(platform::input::Action::use) && !state.use_pressed;
}

// using the hotbar chestplate swaps it with the worn elytra, the same right click a player would make
void use_selected_item() {
    press_use(true);
}

// a target the fall reaches whether the glide ends now or a tick from now
bool find_elytra_target(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view, double reach) {
    const auto player_ref = sdk::Actor::from_address(player);
    const auto immediate_exit = simulate_trajectory(player_ref, view, true, 0);
    const auto delayed_exit = simulate_trajectory(player_ref, view, true, 1);
    if (immediate_exit.empty() || delayed_exit.empty()) {
        return false;
    }
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(player, targets);
    for (std::size_t index = 0; index < count; ++index) {
        const targeting::Target& target = targets[index];
        if (!valid_target(mace, player, view, target) ||
            (!within_horizontal_range(player, immediate_exit, target, mace.aim_range()) &&
             !within_horizontal_range(player, delayed_exit, target, mace.aim_range()))) {
            continue;
        }
        const Prediction immediate = find_impact(player, immediate_exit, target, reach);
        const Prediction delayed = find_impact(player, delayed_exit, target, reach);
        if (immediate.valid && delayed.valid && immediate.tick >= kMinElytraImpactTick &&
            delayed.tick >= kMinElytraImpactTick) {
            return true;
        }
    }
    return false;
}

bool update_elytra_unequip_swap(const AutoMace& mace, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (sdk::actor::selected_slot(player_ref) != state.armor_target_slot) {
        clear_armor_swap();
        state.elytra_flight =
            state.swapped_item_was_elytra ? ElytraFlight::waiting_for_glide_end : ElytraFlight::aborted_this_flight;
        state.elytra_flight_ticks = 0;
        return gliding(player_ref);
    }
    if (!gliding(player_ref) && state.armor_swap_ticks < 2) {
        restore_armor_slot(player_ref);
        reset_elytra_flight(false);
        return false;
    }
    const int ticks = state.armor_swap_ticks + 1;
    if (ticks == 2) {
        if (using_item(player_ref) || use_claimed()) {
            return true;
        }
        use_selected_item();
        state.saw_downward_motion = false;
    }
    // the click lands between ticks: whatever the worn chestplate slot held is in the hotbar slot now
    if (ticks == 3) {
        state.swapped_item_was_elytra = is_elytra_slot(player, state.armor_target_slot);
        state.should_reequip_elytra = state.swapped_item_was_elytra && mace.re_equip_elytra();
    }
    state.armor_swap_ticks = ticks;
    if (state.armor_swap_ticks < 4) {
        return true;
    }
    restore_armor_slot(player_ref);
    state.elytra_flight =
        state.swapped_item_was_elytra ? ElytraFlight::waiting_for_glide_end : ElytraFlight::aborted_this_flight;
    state.elytra_flight_ticks = 0;
    if (!gliding(player_ref)) {
        reset_elytra_flight(false);
        return false;
    }
    return true;
}

void update_elytra_reequip_swap(sdk::Actor player) {
    if (sdk::actor::selected_slot(player) != state.armor_target_slot) {
        clear_armor_swap();
        state.should_reequip_elytra = false;
        state.saw_downward_motion = false;
        return;
    }
    const int ticks = state.armor_swap_ticks + 1;
    if (ticks == 2) {
        if (using_item(player) || use_claimed()) {
            return;
        }
        use_selected_item();
    }
    state.armor_swap_ticks = ticks;
    if (state.armor_swap_ticks < 4) {
        return;
    }
    restore_armor_slot(player);
    state.should_reequip_elytra = false;
    state.saw_downward_motion = false;
}

void update_bounce_reequip(const AutoMace& mace, std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!state.should_reequip_elytra) {
        return;
    }
    if (!mace.re_equip_elytra()) {
        restore_armor_slot(player_ref);
        state.should_reequip_elytra = false;
        state.saw_downward_motion = false;
        return;
    }
    if (armor_swap_active(true)) {
        update_elytra_reequip_swap(player_ref);
        return;
    }
    const double motion = vertical_motion(player_ref);
    if (motion < -0.05) {
        state.saw_downward_motion = true;
    }
    if (!state.saw_downward_motion || motion <= 0.05 || state.weapon_swap_active || state.release_pending ||
        using_item(player_ref) || use_claimed()) {
        return;
    }
    const int elytra_slot = find_elytra_slot(player);
    if (elytra_slot < 0) {
        state.should_reequip_elytra = false;
        return;
    }
    state.armor_original_slot = sdk::actor::selected_slot(player_ref);
    state.armor_target_slot = elytra_slot;
    state.armor_swap_to_elytra = true;
    state.armor_swap_ticks = 0;
    sdk::actor::select_slot(player_ref, elytra_slot);
}

// true while the elytra keeps the module from aiming or attacking
bool update_elytra_state(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!mace.auto_unequip_elytra()) {
        restore_armor_slot(player_ref);
        reset_elytra_flight(true);
        return gliding(player_ref);
    }
    if (armor_swap_active(false)) {
        return update_elytra_unequip_swap(mace, player);
    }
    if (armor_swap_active(true)) {
        update_elytra_reequip_swap(player_ref);
        return gliding(player_ref);
    }
    if (!gliding(player_ref)) {
        update_bounce_reequip(mace, player);
        reset_elytra_flight(false);
        return false;
    }
    if (state.elytra_flight == ElytraFlight::waiting_for_glide_end) {
        if (++state.elytra_flight_ticks > kElytraExitTimeoutTicks) {
            state.elytra_flight = ElytraFlight::aborted_this_flight;
        }
        return true;
    }
    if (state.elytra_flight == ElytraFlight::aborted_this_flight || state.weapon_swap_active || state.release_pending ||
        using_item(player_ref) || view.on_ground || sdk::entity::has_component(player_ref, kWasInWater) ||
        in_liquid(player, view, "lava") || sdk::actor::has_flag(player_ref, sdk::actor::flag::riding) ||
        sdk::actor::is_flying() || !can_operate(mace, player) || !has_mace_in_hotbar(player)) {
        return true;
    }
    const int chestplate_slot = find_best_chestplate_slot(player);
    if (chestplate_slot < 0 || use_claimed() || !find_elytra_target(mace, player, view, mace_reach())) {
        return true;
    }
    state.armor_original_slot = sdk::actor::selected_slot(player_ref);
    state.armor_target_slot = chestplate_slot;
    state.armor_swap_to_elytra = false;
    state.armor_swap_ticks = 0;
    sdk::actor::select_slot(player_ref, chestplate_slot);
    state.swapped_item_was_elytra = false;
    return true;
}

// ---- tick ----

void game_tick(const AutoMace& mace, std::uintptr_t player, const sdk::actor::View& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    ++state.tick;
    // the use click from an armour swap goes back up the tick after
    if (state.use_pressed) {
        press_use(false);
    }
    const bool elytra_busy = update_elytra_state(mace, player, view);
    if (elytra_busy) {
        release_rotation();
    } else {
        update_aim(mace, player, view);
    }

    bool released_attack_this_tick = false;
    if (state.release_pending) {
        state.release_pending = false;
        released_attack_this_tick = true;
    }

    if (state.weapon_swap_active && state.axe_attack_pending) {
        attack_target(player_ref, state.target);
        state.axe_attack_pending = false;
        complete_stun_slam_followup(player_ref);
        return;
    }
    if (state.weapon_swap_active && state.mace_attack_pending) {
        attack_target(player_ref, state.target);
        state.mace_attack_pending = false;
        state.weapon_swap_ticks = 0;
        return;
    }
    if (state.weapon_swap_active && state.stun_slam_followup_pending) {
        if (state.tick <= state.original_attack_tick) {
            return;
        }
        if (hit_target(mace, player, view) != state.target) {
            abort_weapon_swap(player_ref);
            return;
        }
        complete_stun_slam_followup(player_ref);
        return;
    }
    if (state.weapon_swap_active && state.weapon_swap_ticks++ > 1) {
        if (state.original_slot != -1) {
            sdk::actor::select_slot(player_ref, state.original_slot);
            state.original_slot = -1;
        }
        clear_weapon_swap();
    }
    if (!released_attack_this_tick && !elytra_busy) {
        update_auto_attack(mace, player, view);
    }
}

void reset(std::uintptr_t player) {
    const auto player_ref = sdk::Actor::from_address(player);
    restore_armor_slot(player_ref);
    release_rotation();
    if (state.use_pressed) {
        press_use(false);
    }
    if (player != 0 && state.original_slot != -1) {
        sdk::actor::select_slot(player_ref, state.original_slot);
    }
    state = State{};
}

void on_turn(sdk::LocalPlayer local_player_ref, float* delta) {
    const auto player = local_player_ref.address();
    const AutoMace* mace = module();
    std::lock_guard lock(state_mutex);
    if (mace == nullptr || player == 0) {
        if (state.controller || state.weapon_swap_active || state.armor_target_slot >= 0 || state.use_pressed) {
            reset(player);
        }
        return;
    }
    // a physical attack press (or anyone's click) holds the auto attack off for 50 ms
    const bool physical = platform::input::down(platform::input::Action::attack);
    if (physical && !state.physical_was_down) {
        state.input_at = Clock::now();
    }
    state.physical_was_down = physical;
    sdk::actor::View view;
    if (!sdk::actor::read_view(sdk::as_actor(local_player_ref), view)) {
        return;
    }
    const auto now = Clock::now();
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        game_tick(*mace, player, view);
    }
    step_rotation(view, delta);
}

// a click about to land (the player's or another module's): the mace takes it instead
bool on_attack(std::uintptr_t, std::uintptr_t target) {
    const AutoMace* mace = module();
    const std::uintptr_t player = sdk::actor::local_player().address();
    if (mace == nullptr || player == 0) {
        return true;
    }
    std::lock_guard lock(state_mutex);
    state.input_at = Clock::now();
    const std::uint32_t identifier = sdk::entity::identifier_or(sdk::Actor::from_address(target), {}).raw;
    // the stun slam's held axe hit goes through, and the mace follows on the next tick
    if (state.weapon_swap_active && state.stun_slam_followup_pending && identifier == state.target) {
        if (!holding_axe(sdk::Actor::from_address(player))) {
            abort_weapon_swap(sdk::Actor::from_address(player));
            return true;
        }
        complete_stun_slam_followup(sdk::Actor::from_address(player));
        return true;
    }
    return !handle_attack(*mace, player, identifier);
}

void install() {
    local_player::listen_turn(&on_turn);
    game_mode::filter_attack(&on_attack);
}

void remove() {
    std::lock_guard lock(state_mutex);
    reset(sdk::actor::local_player().address());
}

}

const Registration registration{install, nullptr, remove};

}
