#include "engine/hook/Manager.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/silentAura/SilentAura.hpp"
#include "modules/player/hitSwap/HitSwap.hpp"
#include "modules/combat/clicking/ClickTiming.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/silentRotation/SilentRotation.hpp"
#include "engine/hook/packetReceive/PacketReceive.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/math/Angle.hpp"
#include "engine/math/Random.hpp"
#include "modules/movement/scaffold/Services.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/actor/View.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <limits>
#include <mutex>
#include <optional>
#include <random>
#include <vector>

namespace bigtittes::engine::hook::impl::silent_aura {
namespace {

using client::feature::impl::combat::SilentAura;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uint32_t kIsDead = sdk::entity::type_hash("IsDeadFlagComponent");
constexpr std::uint32_t kHurtTime = sdk::entity::type_hash("MobHurtTimeComponent");
// bedrock drops every hit for the 10 ticks after one lands (the hurt time counts them down), so a hit only goes out
// once the target is a tick from taking damage again
constexpr int kLandingHurtTime = 1;
// after a hit, how long the server's hurt event gets to come back before the hit counts as lost and the next click
// tries again
constexpr auto kConfirmWait = std::chrono::milliseconds(250);
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr float kEyeHeight = sdk::actor::kEyeHeight;
// vanilla survival reach, what a click's mouse-over reaches
constexpr double kBaseRange = 3.0;
constexpr float kReadyAngle = 3.0F;
// the reference's rotation manager steps its controller 50 times a tick at the default mouse sensitivity, where one
// mouse step is 0.15 degrees
constexpr int kControllerUpdates = 50;
constexpr float kDegreesPerStep = 0.15F;
constexpr auto kTick = std::chrono::milliseconds(50);

std::mt19937& random_engine() {
    std::mt19937& engine = logic::random_engine();
    return engine;
}

double uniform(double low, double high) {
    return std::uniform_real_distribution<double>(low, high)(random_engine());
}

// SilentAuraAimJitter: a slowly wandering offset that picks a new goal every 100 to 1000 ms
class AimJitter {
public:
    AimJitter(double low, double high) : low_(low), high_(high) {
    }

    [[nodiscard]] double current() const {
        return current_;
    }

    void update() {
        const auto now = Clock::now();
        if (now - retargeted_at_ >= wait_) {
            retargeted_at_ = now;
            wait_ = std::chrono::milliseconds(static_cast<int>(uniform(100.0, 1000.0)));
            target_ = uniform(low_, high_);
        }
        if (target_ > current_) {
            current_ = std::min(current_ + 0.01 + uniform(0.0, 0.05), target_);
        } else if (target_ < current_) {
            current_ = std::max(current_ - 0.01 - uniform(0.0, 0.05), target_);
        }
    }

private:
    double low_;
    double high_;
    double current_ = 0.0;
    double target_ = 0.0;
    Clock::time_point retargeted_at_{};
    std::chrono::milliseconds wait_{0};
};

// AdaptiveRotationController in absolute mode with the settings SilentAura gives it: steps clamped to what is left,
// no tolerance, no axis scaling, no acceleration. it moves its own (silent) rotation in mouse steps, the camera
// never sees it
struct Controller {
    float current_yaw = 0.0F;
    float current_pitch = 0.0F;
    float target_yaw = 0.0F;
    float target_pitch = 0.0F;
    float pending_yaw = 0.0F;
    float pending_pitch = 0.0F;
};

struct Target {
    targeting::Target target;
    float distance = 0.0F;
    float angle = 0.0F;
    double rank = 0.0;
    float delta[3]{};
};

struct State {
    std::optional<Target> target;
    std::optional<Controller> controller;
    bool ready_to_attack = false;
    bool on_target = false;
    bool breaking_blocks = false;
    float yaw_integral = 0.0F;
    float pitch_integral = 0.0F;
    float pitch_proportional_scale = 1.0F;
    float pitch_integral_scale = 1.0F;
    float yaw_proportional_scale = 1.0F;
    float yaw_integral_scale = 1.0F;
    float managed_yaw = 0.0F;
    float managed_pitch = 0.0F;
    float previous_managed_yaw = 0.0F;
    float previous_managed_pitch = 0.0F;
    Clock::time_point ticked_at{};
    Clock::time_point break_timer{};
    double break_wait = 0.0;
    long long next_click = 0;
    // the last hit sent and when, until its hurt event shows up on the target
    std::uint32_t unconfirmed = 0;
    Clock::time_point attacked_at{};
    bool was_dead = false;
    AimJitter pitch_jitter{-0.3, 0.25};
    AimJitter x_jitter{-0.15, 0.15};
    AimJitter z_jitter{-0.15, 0.15};
};

std::mutex state_mutex;
State state;
auto_clicker::ClickEngine click_engine;

SilentAura* module() {
    return client::feature::Manager::instance().enabled<SilentAura>();
}

long long now_ms() {
    return std::chrono::duration_cast<std::chrono::milliseconds>(Clock::now().time_since_epoch()).count();
}

struct Look {
    float eye[3]{};
    float motion[3]{};
    float yaw = 0.0F;
    float pitch = 0.0F;
};

bool read_look(sdk::Actor player, Look& out) {
    const std::uintptr_t vector = sdk::entity::find_component(player, kStateVector, kStateVectorSize);
    float rotation[2]{};
    if (!sdk::entity::read_floats(vector, out.eye, 3) ||
        !sdk::entity::read_floats(vector + kStateVectorDelta, out.motion, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(player, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return false;
    }
    out.pitch = rotation[0];
    out.yaw = rotation[1];
    return true;
}

// RotationVectorMath: yaw and pitch from the eye to a point
void angles_to(const float* eye, double x, double y, double z, float& yaw, float& pitch) {
    const double dx = x - eye[0];
    const double dy = y - eye[1];
    const double dz = z - eye[2];
    yaw = static_cast<float>(std::atan2(-dx, dz) * kRadians);
    pitch = static_cast<float>(-std::atan2(dy, std::hypot(dx, dz)) * kRadians);
}

// computeAimCoords: the target's feet height under its middle, or under the closest point of its box. the previous
// position is the current one less the tick's movement
std::array<double, 6> aim_coords(const SilentAura& aura, const Look& view, const Target& target) {
    const auto& box = target.target;
    double x = (box.low[0] + box.high[0]) * 0.5;
    double z = (box.low[2] + box.high[2]) * 0.5;
    if (aura.closest_area()) {
        x = std::clamp(static_cast<double>(view.eye[0]), static_cast<double>(box.low[0]),
                       static_cast<double>(box.high[0]));
        z = std::clamp(static_cast<double>(view.eye[2]), static_cast<double>(box.low[2]),
                       static_cast<double>(box.high[2]));
    }
    const double y = box.low[1];
    return {x, y, z, x - target.delta[0], y - target.delta[1], z - target.delta[2]};
}

// the distance from the player's feet, like Entity.getDistance
double feet_distance(const Look& view, double x, double y, double z) {
    const double dx = x - view.eye[0];
    const double dy = y - (view.eye[1] - kEyeHeight);
    const double dz = z - view.eye[2];
    return std::sqrt(dx * dx + dy * dy + dz * dz);
}

double attack_range(const SilentAura& aura) {
    return kBaseRange + aura.extra_swing_distance();
}

bool in_range(const SilentAura& aura, const Look& view, const Target& target) {
    const auto coords = aim_coords(aura, view, target);
    return feet_distance(view, coords[0], coords[1], coords[2]) <= attack_range(aura);
}

bool hotbar_has_axe(sdk::Actor player) {
    sdk::actor::HeldItem item;
    for (int slot = 0; slot < 9; ++slot) {
        if (sdk::actor::hotbar_item(player, slot, item) && item.count > 0 && item.name.ends_with("_axe")) {
            return true;
        }
    }
    return false;
}

// a player holding up a shield that faces us
bool shielded(sdk::Actor player, const Look& view, const Target& target) {
    if (!target.target.player || !sdk::actor::has_flag(player, target.target.identifier, sdk::actor::flag::blocking)) {
        return false;
    }
    float rotation[2]{};
    if (!sdk::entity::read_floats(
            sdk::entity::find_component(player, target.target.identifier, kActorRotation, kActorRotationSize), rotation,
            2)) {
        return true;
    }
    float towards_us = 0.0F;
    float ignored = 0.0F;
    const float eye[3]{target.target.position[0], target.target.position[1], target.target.position[2]};
    angles_to(eye, view.eye[0], view.eye[1], view.eye[2], towards_us, ignored);
    return std::abs(logic::wrap_degrees(towards_us - rotation[1])) < 90.0F;
}

bool valid_target(const SilentAura& aura, std::uintptr_t player, const Look& view, const Target& target) {
    const auto player_ref = sdk::Actor::from_address(player);
    if (!in_range(aura, view, target) || target.angle > static_cast<float>(aura.max_angle()) / 2.0F ||
        !targeting::allowed(player, target.target, aura.target_filter(), view.eye)) {
        return false;
    }
    if (aura.shield_check() && shielded(player_ref, view, target)) {
        // HitSwap with an axe in the hotbar breaks the shield anyway
        const auto* hit_swap = client::feature::Manager::instance().find<client::feature::impl::player::HitSwap>();
        if (hit_swap == nullptr || !hit_swap->is_enabled() || !hit_swap->axes() || !hotbar_has_axe(player_ref)) {
            return false;
        }
    }
    return !aura.limit_to_items() || sdk::actor::held_matches(player_ref, aura.allowed_items());
}

Target describe(sdk::Actor player, const Look& view, const targeting::Target& found) {
    Target target{found};
    float closest[3]{};
    float squared = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        closest[axis] = std::clamp(view.eye[axis], found.low[axis], found.high[axis]);
        squared += (view.eye[axis] - closest[axis]) * (view.eye[axis] - closest[axis]);
    }
    target.distance = std::sqrt(squared);
    float yaw = 0.0F;
    float pitch = 0.0F;
    angles_to(view.eye, (found.low[0] + found.high[0]) * 0.5, view.eye[1], (found.low[2] + found.high[2]) * 0.5, yaw,
              pitch);
    target.angle = std::abs(logic::wrap_degrees(yaw - view.yaw));
    float state_vector[6]{};
    if (sdk::entity::read_floats(sdk::entity::find_component(player, found.identifier, kStateVector, kStateVectorSize),
                                 state_vector, 6)) {
        for (int axis = 0; axis < 3; ++axis) {
            target.delta[axis] = state_vector[axis] - state_vector[axis + 3];
        }
    }
    return target;
}

double rank(const SilentAura& aura, std::uintptr_t player, const Target& target) {
    switch (aura.target_mode()) {
    case SilentAura::TargetMode::yaw:
        return target.angle;
    case SilentAura::TargetMode::armor:
        return target.target.player ? targeting::armor_value(player, target.target.identifier) : target.distance;
    case SilentAura::TargetMode::threat:
        return target.target.player ? targeting::weapon_value(player, target.target.identifier) : target.distance;
    // other players' health never reaches the client on bedrock, so health ranks like distance
    case SilentAura::TargetMode::health:
    case SilentAura::TargetMode::distance:
        break;
    }
    return target.distance;
}

void randomize_gains() {
    state.pitch_proportional_scale = static_cast<float>(0.85 + uniform(0.0, 0.3));
    state.pitch_integral_scale = static_cast<float>(0.85 + uniform(0.0, 0.3));
    state.yaw_proportional_scale = static_cast<float>(0.8 + uniform(0.0, 0.4));
    state.yaw_integral_scale = static_cast<float>(0.85 + uniform(0.0, 0.3));
}

void reset_targeting() {
    state.pitch_integral = 0.0F;
    state.yaw_integral = 0.0F;
    state.target.reset();
    state.ready_to_attack = false;
    state.controller.reset();
    silent_rotation::release(&state);
}

// how far the silent yaw is from facing the target's middle
float angular_distance(const Look& view, const Target& target) {
    const auto& box = target.target;
    float yaw = 0.0F;
    float pitch = 0.0F;
    angles_to(view.eye, (box.low[0] + box.high[0]) * 0.5, view.eye[1], (box.low[2] + box.high[2]) * 0.5, yaw, pitch);
    return std::abs(logic::wrap_degrees(yaw - state.managed_yaw));
}

void update_target(const SilentAura& aura, std::uintptr_t player, const Look& view) {
    std::uint32_t self = 0;
    if (!sdk::entity::read_bytes(player + kContextIdentifier, &self, sizeof(self))) {
        return;
    }
    std::array<targeting::Target, targeting::max_targets> found{};
    const std::size_t count = targeting::living(player, found);
    std::vector<Target> candidates;
    for (std::size_t index = 0; index < count; ++index) {
        if (found[index].identifier == self) {
            continue;
        }
        Target target = describe(sdk::Actor::from_address(player), view, found[index]);
        if (!valid_target(aura, player, view, target)) {
            continue;
        }
        target.rank = rank(aura, player, target);
        candidates.push_back(target);
    }
    std::stable_sort(candidates.begin(), candidates.end(), [](const Target& a, const Target& b) {
        return a.rank < b.rank;
    });
    if (aura.switch_targets()) {
        std::stable_sort(candidates.begin(), candidates.end(), [](const Target& a, const Target& b) {
            return a.target.identifier < b.target.identifier;
        });
    }
    if (candidates.empty()) {
        reset_targeting();
        return;
    }
    const Target& selected = candidates.front();
    if (!state.target || state.target->target.identifier != selected.target.identifier) {
        randomize_gains();
    }
    state.target = selected;
    state.ready_to_attack = state.controller.has_value() && angular_distance(view, selected) < kReadyAngle &&
        in_range(aura, view, selected);
}

// SilentAuraRotationController.getSpeed: the aim speed times a log-normal draw, slower inside 0.8 blocks
float controller_speed(const SilentAura& aura, const Look& view) {
    std::normal_distribution<double> gaussian(0.0, 1.0);
    double multiplier = std::exp(0.65 + 0.25 * gaussian(random_engine()));
    multiplier = std::clamp(multiplier, 1.4, 3.0);
    double speed = aura.aim_speed() * multiplier;
    if (state.target) {
        const auto& box = state.target->target;
        const double distance =
            feet_distance(view, (box.low[0] + box.high[0]) * 0.5, box.low[1], (box.low[2] + box.high[2]) * 0.5);
        if (distance < 0.8) {
            speed *= distance / 0.8;
        }
    }
    return static_cast<float>(speed);
}

// one FixedRotationController update and applyPendingMovement, in absolute mode at the default sensitivity
void step_controller(Controller& controller, float speed) {
    const auto predicted = [&](float& yaw, float& pitch) {
        yaw = controller.current_yaw + static_cast<float>(static_cast<int>(controller.pending_yaw)) * kDegreesPerStep;
        pitch = controller.current_pitch -
            static_cast<float>(static_cast<int>(-controller.pending_pitch)) * kDegreesPerStep;
    };
    const auto add_step = [](float pending, double error, double step) {
        const double remaining = std::abs(error / kDegreesPerStep);
        const double applied = std::min(step, remaining);
        return static_cast<float>(error > 0.0 ? pending + applied : pending - applied);
    };
    const auto outside = [](double error) {
        return std::llround(error / kDegreesPerStep) > 0;
    };
    float predicted_yaw = 0.0F;
    float predicted_pitch = 0.0F;
    predicted(predicted_yaw, predicted_pitch);
    const double yaw_error = logic::wrap_degrees(std::fmod(controller.target_yaw - predicted_yaw, 360.0F));
    if (outside(std::abs(yaw_error))) {
        controller.pending_yaw = add_step(controller.pending_yaw, yaw_error, speed * 0.25);
    }
    const float pitch_now = controller.current_pitch == -90.0F ? -89.99F : controller.current_pitch;
    predicted_yaw =
        controller.current_yaw + static_cast<float>(static_cast<int>(controller.pending_yaw)) * kDegreesPerStep;
    predicted_pitch = pitch_now - static_cast<float>(static_cast<int>(-controller.pending_pitch)) * kDegreesPerStep;
    const double pitch_error = logic::wrap_degrees(std::fmod(controller.target_pitch - predicted_pitch, 360.0F));
    if (outside(std::abs(pitch_error))) {
        controller.pending_pitch = add_step(controller.pending_pitch, pitch_error, speed * 0.25);
    }
    const int yaw_steps = static_cast<int>(controller.pending_yaw);
    const int pitch_steps = static_cast<int>(controller.pending_pitch);
    controller.current_yaw += static_cast<float>(yaw_steps) * kDegreesPerStep;
    controller.current_pitch =
        std::clamp(controller.current_pitch + static_cast<float>(pitch_steps) * kDegreesPerStep, -90.0F, 90.0F);
    controller.pending_yaw -= static_cast<float>(yaw_steps);
    controller.pending_pitch -= static_cast<float>(pitch_steps);
}

void update_aim(const SilentAura& aura, std::uintptr_t player, const Look& view) {
    if (!state.target) {
        reset_targeting();
        return;
    }
    state.pitch_jitter.update();
    state.x_jitter.update();
    state.z_jitter.update();
    const auto coords = aim_coords(aura, view, *state.target);
    const double target_x = coords[0];
    const double target_y = coords[1];
    const double target_z = coords[2];
    const double distance = feet_distance(view, target_x, target_y, target_z);
    const double motion_x = target_x - coords[3];
    const double motion_z = target_z - coords[5];
    const double target_motion = std::sqrt(motion_x * motion_x + motion_z * motion_z);
    const double jittered_x = target_x + state.x_jitter.current() * (1.0 + target_motion);
    const double jittered_z = target_z + state.z_jitter.current() * (1.0 + target_motion);
    const double height = state.target->target.high[1] - state.target->target.low[1];
    const double eye_y = view.eye[1];
    const double jittered_y = eye_y < target_y
        ? target_y + state.pitch_jitter.current() * 0.5
        : std::min(eye_y, target_y + height) - 0.275 + state.pitch_jitter.current();
    if (!state.controller) {
        // a new controller starts where the view is now; without one the silent rotation is the view
        state.managed_yaw = state.previous_managed_yaw = view.yaw;
        state.managed_pitch = state.previous_managed_pitch = view.pitch;
        state.controller = Controller{view.yaw, view.pitch, view.yaw, view.pitch, 0.0F, 0.0F};
        return;
    }
    float desired_yaw = 0.0F;
    float ignored = 0.0F;
    angles_to(view.eye, jittered_x, jittered_y, jittered_z, desired_yaw, ignored);
    float target_pitch = 0.0F;
    angles_to(view.eye, target_x, jittered_y, target_z, ignored, target_pitch);
    const float managed_yaw = state.managed_yaw;
    const float managed_pitch = state.managed_pitch;
    float yaw_error = logic::wrap_degrees(desired_yaw - managed_yaw);
    float pitch_error = logic::wrap_degrees(target_pitch - managed_pitch);
    const float previous_pitch_step = managed_pitch - state.previous_managed_pitch;
    float previous_yaw_step = managed_yaw - state.previous_managed_yaw;
    constexpr float kIntegrationStep = 0.05F;
    const bool same_direction =
        std::signbit(yaw_error) == std::signbit(previous_yaw_step) && yaw_error != 0.0F && previous_yaw_step != 0.0F;
    const double player_speed = std::hypot(view.motion[0], view.motion[2]);
    const float pitch_proportional = 0.45F * state.pitch_proportional_scale;
    const float pitch_integral_gain = 0.91F * state.pitch_integral_scale;
    float yaw_proportional = (state.on_target ? 0.05F : 0.1F) * state.yaw_proportional_scale;
    const float yaw_integral_gain = 0.33F * state.yaw_integral_scale;
    if (std::abs(view.motion[1]) > 0.1F) {
        pitch_error *= static_cast<float>(1.0 + uniform(0.0, 0.32));
    }
    if (same_direction && std::abs(yaw_error) < 20.0F) {
        yaw_proportional *= 2.5F;
        previous_yaw_step *= static_cast<float>(1.0 + std::min(target_motion + player_speed, 0.25));
    }
    if (distance < 0.8) {
        const double scale = distance / 0.8;
        pitch_error *= static_cast<float>(scale * scale);
        yaw_error *= static_cast<float>(scale);
    }
    const float pitch_control = pitch_error - previous_pitch_step +
        previous_yaw_step * kIntegrationStep * (uniform(0.0, 1.0) >= 0.5 ? -1.0F : 1.0F);
    const float yaw_control = yaw_error - previous_yaw_step;
    state.pitch_integral += pitch_control * kIntegrationStep;
    state.yaw_integral += yaw_control * kIntegrationStep;
    const float pitch_adjustment = pitch_proportional * pitch_control + pitch_integral_gain * state.pitch_integral;
    float yaw_adjustment = yaw_proportional * yaw_control + yaw_integral_gain * state.yaw_integral;
    if (std::abs(yaw_error) > 120.0F) {
        state.yaw_integral = 0.0F;
        yaw_adjustment = 0.0F;
    }
    state.controller->target_yaw = managed_yaw + yaw_error + yaw_adjustment / 3.0F;
    state.controller->target_pitch = managed_pitch + pitch_adjustment;
}

// the rotation manager's tick: step the controller, then the silent rotation is wherever it got to
void advance_rotation(const SilentAura& aura, const Look& view) {
    state.previous_managed_yaw = state.managed_yaw;
    state.previous_managed_pitch = state.managed_pitch;
    if (!state.controller) {
        state.managed_yaw = view.yaw;
        state.managed_pitch = view.pitch;
        silent_rotation::release(&state);
        return;
    }
    for (int update = 0; update < kControllerUpdates; ++update) {
        step_controller(*state.controller, controller_speed(aura, view));
    }
    state.managed_yaw = state.controller->current_yaw;
    state.managed_pitch = std::clamp(state.controller->current_pitch, -90.0F, 90.0F);
    (void)silent_rotation::set(&state, state.managed_yaw, state.managed_pitch, aura.proper_movement());
}

// the entity a click along that look lands on, inside vanilla reach and in front of any block
std::optional<targeting::Target> mouse_over(sdk::Actor player, const Look& view, float look_yaw, float look_pitch) {
    const float yaw = look_yaw / kRadians;
    const float pitch = look_pitch / kRadians;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    sdk::actor::View eye_view;
    double block_distance = kBaseRange;
    if (sdk::actor::read_view(player, eye_view)) {
        const auto hit = logic::scaffold::raycast(eye_view, look_yaw, look_pitch, kBaseRange);
        if (hit.block) {
            block_distance =
                std::sqrt(std::pow(hit.point[0] - view.eye[0], 2) + std::pow(hit.point[1] - view.eye[1], 2) +
                          std::pow(hit.point[2] - view.eye[2], 2));
        }
    }
    std::uint32_t self = 0;
    if (!sdk::entity::read_bytes(player.address() + kContextIdentifier, &self, sizeof(self))) {
        return std::nullopt;
    }
    std::array<targeting::Target, targeting::max_targets> found{};
    const std::size_t count = targeting::living(player.address(), found);
    std::optional<targeting::Target> best;
    double best_distance = block_distance;
    for (std::size_t index = 0; index < count; ++index) {
        if (found[index].identifier == self) {
            continue;
        }
        double enter = 0.0;
        double leave = std::numeric_limits<double>::max();
        bool hit = true;
        for (int axis = 0; axis < 3 && hit; ++axis) {
            if (std::abs(look[axis]) < 1.0e-7F) {
                hit = view.eye[axis] >= found[index].low[axis] && view.eye[axis] <= found[index].high[axis];
                continue;
            }
            double first = (found[index].low[axis] - view.eye[axis]) / look[axis];
            double second = (found[index].high[axis] - view.eye[axis]) / look[axis];
            if (first > second) {
                std::swap(first, second);
            }
            enter = std::max(enter, first);
            leave = std::min(leave, second);
            hit = enter <= leave;
        }
        if (hit && enter <= best_distance) {
            best_distance = enter;
            best = found[index];
        }
    }
    return best;
}

int hurt_time(sdk::Actor actor) {
    std::int32_t value = 0;
    return actor &&
            sdk::entity::read_bytes(sdk::entity::find_component(actor, kHurtTime, sizeof(value)), &value, sizeof(value))
        ? value
        : 0;
}

// a hit while the target still has hurt time is thrown away by the server, and one sent before the last hit's hurt
// event came back would land in that same window
bool will_land(std::uintptr_t actor, std::uint32_t identifier) {
    const int hurt = hurt_time(sdk::Actor::from_address(actor));
    if (state.unconfirmed == identifier) {
        if (hurt > kLandingHurtTime) {
            state.unconfirmed = 0;
            return false;
        }
        if (Clock::now() - state.attacked_at < kConfirmWait) {
            return false;
        }
    }
    return hurt <= kLandingHurtTime;
}

bool can_attack() {
    return state.ready_to_attack && !state.breaking_blocks && !rendering::is_menu_visible() &&
        rendering::is_game_cursor_locked();
}

// the built in clicker: a left click on the clicker's rhythm, landing on whatever the silent look is on
void click(const SilentAura& aura, std::uintptr_t player, const Look& view) {
    const auto player_ref = sdk::Actor::from_address(player);
    const long long now = now_ms();
    if (now < state.next_click) {
        return;
    }
    state.next_click =
        now + click_engine.next_delay(aura.minimum_cps(), std::max(aura.minimum_cps(), aura.maximum_cps()), 1, now);
    if (!can_attack()) {
        return;
    }
    sdk::actor::swing(player_ref);
    // the server checks the hit against the look it already has, the aim this tick only reaches it with the next
    // auth input
    float yaw = state.managed_yaw;
    float pitch = state.managed_pitch;
    (void)silent_rotation::last_sent(yaw, pitch);
    const auto hit = mouse_over(player_ref, view, yaw, pitch);
    if (!hit) {
        return;
    }
    const std::uintptr_t target = sdk::actor::actor_of(player_ref, hit->identifier).address();
    if (will_land(target, hit->identifier) && sdk::actor::attack(player_ref, sdk::Actor::from_address(target), hit->position)) {
        state.unconfirmed = hit->identifier;
        state.attacked_at = Clock::now();
    }
}

// Break blocks: with the attack button held on a block, the aura lets go so the block can be mined
bool handle_break_blocks(const SilentAura& aura, std::uintptr_t player) {
    if (!aura.break_blocks() ||
        Clock::now() - state.break_timer < std::chrono::duration<double, std::milli>(state.break_wait)) {
        return false;
    }
    if (aura.break_blocks_whitelist() && !sdk::actor::held_matches(sdk::Actor::from_address(player), aura.block_break_items())) {
        return false;
    }
    logic::scaffold::Hit hit;
    if (logic::scaffold::game_hit(player, hit) && hit.block && platform::input::held(platform::input::Action::attack)) {
        return true;
    }
    state.break_wait = aura.break_blocks_delay();
    state.break_timer = Clock::now();
    return false;
}

void publish(SilentAura& aura, std::uintptr_t player, const Look& view) {
    SilentAura::Shown shown;
    if (state.target) {
        const auto& box = state.target->target;
        shown.valid = true;
        shown.identifier = box.identifier;
        std::copy(box.position, box.position + 3, shown.position);
        std::copy(box.low, box.low + 3, shown.low);
        std::copy(box.high, box.high + 3, shown.high);
        std::copy(state.target->delta, state.target->delta + 3, shown.delta);
        shown.ring_radius = box.player ? 0.7F : box.high[0] - box.low[0];
        const auto hit =
            state.controller ? mouse_over(sdk::Actor::from_address(player), view, state.managed_yaw, state.managed_pitch) : std::nullopt;
        shown.looking = hit && hit->identifier == box.identifier && in_range(aura, view, *state.target);
    }
    state.on_target = shown.looking;
    aura.publish(shown);
}

void tick(SilentAura& aura, std::uintptr_t player, const Look& view) {
    state.breaking_blocks = handle_break_blocks(aura, player);
    if (state.breaking_blocks) {
        reset_targeting();
        return;
    }
    const bool dead = sdk::entity::has_component(sdk::Actor::from_address(player), kIsDead);
    if (aura.disable_on_death() && dead && !state.was_dead) {
        state.was_dead = true;
        reset_targeting();
        aura.set_enabled(false);
        return;
    }
    state.was_dead = dead;
    if (!rendering::is_game_cursor_locked() || rendering::is_menu_visible() ||
        (aura.require_mouse_down() && !platform::input::held(platform::input::Action::attack))) {
        reset_targeting();
        return;
    }
    update_target(aura, player, view);
    update_aim(aura, player, view);
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    SilentAura* aura = module();
    std::lock_guard lock(state_mutex);
    if (aura == nullptr || player == 0) {
        if (state.target || state.controller) {
            reset_targeting();
            if (auto* any = client::feature::Manager::instance().find<SilentAura>()) {
                any->publish({});
            }
        }
        return;
    }
    Look view;
    if (!read_look(sdk::as_actor(local_player_ref), view)) {
        return;
    }
    const auto now = Clock::now();
    if (now - state.ticked_at >= kTick) {
        state.ticked_at = now;
        tick(*aura, player, view);
        advance_rotation(*aura, view);
        publish(*aura, player, view);
    }
    click(*aura, player, view);
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    std::lock_guard lock(state_mutex);
    reset_targeting();
}

}

const Registration registration{install, nullptr, remove};

}
