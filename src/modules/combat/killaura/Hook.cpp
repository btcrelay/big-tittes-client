#include "engine/hook/Manager.hpp"
#include "engine/hook/localPlayer/Turn.hpp"

#include "modules/Manager.hpp"
#include "modules/combat/killaura/Killaura.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/sdk/actor/Attack.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "platform/Input.hpp"
#include "engine/math/Angle.hpp"
#include "rendering/Overlay.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <vector>

namespace bigtittes::engine::hook::impl::killaura {
namespace {

using client::feature::impl::combat::Killaura;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;

constexpr std::uint32_t kIsDead = sdk::entity::type_hash("IsDeadFlagComponent");
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr float kBoxExpand = 0.15F;
constexpr auto kTick = std::chrono::milliseconds(50);

struct Candidate {
    targeting::Target target;
    float distance = 0.0F;
    float angle = 0.0F;
    double rank = 0.0;
};

Clock::time_point attacked_at{};
Clock::time_point scanned_at{};
std::vector<Candidate> targets;
double attack_wait = 0.0;
bool was_dead = false;

template <typename T>
bool read(std::uintptr_t address, T& value) {
    return sdk::entity::read_bytes(address, &value, sizeof(value));
}

float box_distance(const float* eye, const targeting::Target& target) {
    float squared = 0.0F;
    for (int axis = 0; axis < 3; ++axis) {
        const float closest = std::clamp(eye[axis], target.low[axis], target.high[axis]);
        squared += (eye[axis] - closest) * (eye[axis] - closest);
    }
    return std::sqrt(squared);
}

float yaw_error(const float* eye, float yaw, const targeting::Target& target) {
    const float dx = (target.low[0] + target.high[0]) * 0.5F - eye[0];
    const float dz = (target.low[2] + target.high[2]) * 0.5F - eye[2];
    const float wanted = std::atan2(-dx, dz) * kRadians;
    return std::abs(std::remainder(wanted - yaw, 360.0F));
}

double rank(const Killaura& aura, std::uintptr_t player, const Candidate& candidate) {
    switch (aura.target_mode()) {
    case Killaura::TargetMode::yaw:
        return candidate.angle;
    case Killaura::TargetMode::armor:
        return candidate.target.player ? targeting::armor_value(player, candidate.target.identifier)
                                       : candidate.distance;
    case Killaura::TargetMode::threat:
        return candidate.target.player ? targeting::weapon_value(player, candidate.target.identifier)
                                       : candidate.distance;
    // no health read on our side yet, so health ranks like distance
    case Killaura::TargetMode::health:
    case Killaura::TargetMode::distance:
        break;
    }
    return candidate.distance;
}

std::vector<Candidate> find_targets(const Killaura& aura, std::uintptr_t player, const float* eye, float yaw) {
    std::uint32_t self = 0;
    read(player + kContextIdentifier, self);
    std::array<targeting::Target, targeting::max_targets> found{};
    const std::size_t count = targeting::living(player, found);
    const float swing_range = static_cast<float>(aura.swing_range());
    const float half_angle = static_cast<float>(aura.max_angle()) * 0.5F;
    std::vector<Candidate> targets;
    for (std::size_t index = 0; index < count; ++index) {
        Candidate candidate{found[index]};
        if (candidate.target.identifier == self) {
            continue;
        }
        candidate.distance = box_distance(eye, candidate.target);
        candidate.angle = yaw_error(eye, yaw, candidate.target);
        if (candidate.distance >= swing_range || candidate.angle > half_angle ||
            !targeting::allowed(player, candidate.target, aura.target_filter(), eye)) {
            continue;
        }
        candidate.rank = rank(aura, player, candidate);
        targets.push_back(candidate);
    }
    std::stable_sort(targets.begin(), targets.end(), [](const Candidate& a, const Candidate& b) {
        return a.rank < b.rank;
    });
    if (targets.size() > static_cast<std::size_t>(aura.max_targets())) {
        targets.resize(static_cast<std::size_t>(aura.max_targets()));
    }
    return targets;
}

bool attack(sdk::Actor player, const Candidate& candidate) {
    return sdk::actor::attack(player, sdk::actor::actor_of(player, candidate.target.identifier),
                              candidate.target.position);
}

void publish(Killaura& aura, std::uintptr_t player) {
    std::vector<Killaura::Shown> shown;
    shown.reserve(targets.size());
    const float attack_range = static_cast<float>(aura.attack_range());
    for (const Candidate& candidate : targets) {
        Killaura::Shown box;
        box.identifier = candidate.target.identifier;
        std::copy(candidate.target.position, candidate.target.position + 3, box.position);
        float state[6]{};
        const std::uintptr_t vector =
            sdk::entity::find_component(sdk::Actor::from_address(player), candidate.target.identifier, kStateVector, kStateVectorSize);
        const bool moved = sdk::entity::read_floats(vector, state, 6);
        for (int axis = 0; axis < 3; ++axis) {
            const float expand = axis == 1 ? 0.0F : kBoxExpand;
            box.low[axis] = candidate.target.low[axis] - expand;
            box.high[axis] = candidate.target.high[axis] + expand;
            box.delta[axis] = moved ? state[axis] - state[axis + 3] : 0.0F;
        }
        box.attacking = candidate.distance <= attack_range;
        shown.push_back(box);
    }
    aura.publish(std::move(shown));
}

bool dead(sdk::Actor player) {
    return sdk::entity::has_component(player, kIsDead);
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player_actor = sdk::as_actor(local_player_ref);
    const auto player = local_player_ref.address();
    auto* aura = client::feature::Manager::instance().find<Killaura>();
    if (aura == nullptr || !aura->is_enabled() || player == 0) {
        was_dead = false;
        if (!targets.empty() && aura != nullptr) {
            targets.clear();
            aura->publish({});
        }
        return;
    }
    const bool is_dead = dead(player_actor);
    if (aura->disable_on_death() && is_dead && !was_dead) {
        was_dead = true;
        aura->set_enabled(false);
        return;
    }
    was_dead = is_dead;
    if (is_dead || (aura->gui_check() && (rendering::is_menu_visible() || !rendering::is_game_cursor_locked())) ||
        (aura->require_mouse_down() && !platform::input::held(platform::input::Action::attack)) ||
        (aura->limit_to_items() && !sdk::actor::held_matches(player_actor, aura->allowed_items()))) {
        if (!targets.empty()) {
            targets.clear();
            aura->publish({});
        }
        return;
    }
    const auto now = Clock::now();
    // targeting walks every entity, so it runs once per game tick and the frames in between reuse it
    if (now - scanned_at >= kTick) {
        scanned_at = now;
        float eye[3]{};
        float rotation[2]{};
        if (!sdk::entity::read_floats(sdk::entity::find_component(player_actor, kStateVector, kStateVectorSize), eye, 3) ||
            !sdk::entity::read_floats(sdk::entity::find_component(player_actor, kActorRotation, kActorRotationSize), rotation,
                                      2)) {
            return;
        }
        targets = find_targets(*aura, player, eye, rotation[1]);
        publish(*aura, player);
    }
    if (targets.empty() || now - attacked_at < std::chrono::duration<double, std::milli>(attack_wait)) {
        return;
    }
    const float attack_range = static_cast<float>(aura->attack_range());
    for (const Candidate& candidate : targets) {
        // the attack slot hits without animating the arm, so every attack swings first like a real click
        sdk::actor::swing(player_actor);
        if (candidate.distance <= attack_range) {
            attack(player_actor, candidate);
        }
    }
    attacked_at = Clock::now();
    attack_wait = 1000.0 / std::max(1.0, aura->attacks_per_second());
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    targets.clear();
    scanned_at = {};
    attacked_at = {};
    attack_wait = 0.0;
    was_dead = false;
}

}

const Registration registration{install, nullptr, remove};

}
