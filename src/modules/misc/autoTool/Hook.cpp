#include "engine/sdk/entity/Identifier.hpp"
#include "engine/hook/Manager.hpp"
#include "engine/hook/Backend.hpp"

#include "modules/Manager.hpp"
#include "modules/misc/autoTool/AutoTool.hpp"
#include "engine/hook/localPlayer/Turn.hpp"
#include "engine/hook/targeting/Targets.hpp"
#include "engine/memory/Image.hpp"
#include "engine/sdk/Layout.hpp"
#include "engine/sdk/Offsets.hpp"
#include "engine/sdk/actor/Flags.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/entity/Components.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/world/Block.hpp"
#include "engine/sdk/world/Hit.hpp"
#include "rendering/Overlay.hpp"
#include "engine/abi/Call.hpp"
#include "engine/math/Angle.hpp"
#include "platform/Input.hpp"

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdint>
#include <string_view>

namespace bigtittes::engine::hook::impl::auto_tool {
namespace {

using client::feature::impl::misc::AutoTool;
using Clock = std::chrono::steady_clock;

using namespace sdk::entity::component;
constexpr float kRadians = logic::kDegreesPerRadian;
constexpr float kExtendedReach = 6.0F;
constexpr double kTickMs = 50.0;
using sdk::actor::kHotbarSlots;
constexpr float kBetterThanHand = 1.05F;

class Timer {
public:
    void reset() {
        at_ = Clock::now();
    }
    [[nodiscard]] bool passed(double milliseconds) const {
        return std::chrono::duration<double, std::milli>(Clock::now() - at_).count() >= milliseconds;
    }

private:
    Clock::time_point at_ = Clock::now();
};

struct State {
    int original_slot = -1;
    bool swap_pending = false;
    bool swap_back_pending = false;
    bool swapped = false;
    Timer swap_timer;
    Timer swap_back_timer;
    Timer tick_timer;
};

State state;

enum class Target {
    none,
    block,
    entity,
};

bool sneaking(sdk::Actor actor) {
    return sdk::actor::has_flag(actor, sdk::actor::flag::sneaking);
}

bool ray_hits_box(const float* origin, const float* direction, const float* low, const float* high, float limit,
                  float& hit) {
    float enter = 0.0F;
    float leave = limit;
    for (int axis = 0; axis < 3; ++axis) {
        if (std::abs(direction[axis]) < 1.0e-6F) {
            if (origin[axis] < low[axis] || origin[axis] > high[axis]) {
                return false;
            }
            continue;
        }
        float near_hit = (low[axis] - origin[axis]) / direction[axis];
        float far_hit = (high[axis] - origin[axis]) / direction[axis];
        if (near_hit > far_hit) {
            std::swap(near_hit, far_hit);
        }
        enter = std::max(enter, near_hit);
        leave = std::min(leave, far_hit);
        if (enter > leave) {
            return false;
        }
    }
    hit = enter;
    return true;
}

Target crosshair(sdk::Actor actor, sdk::world::Hit& block) {
    float eye[3]{};
    float rotation[2]{};
    if (!sdk::entity::read_floats(sdk::entity::find_component(actor, kStateVector, kStateVectorSize), eye, 3) ||
        !sdk::entity::read_floats(sdk::entity::find_component(actor, kActorRotation, kActorRotationSize), rotation,
                                  2)) {
        return Target::none;
    }
    const float pitch = rotation[0] / kRadians;
    const float yaw = rotation[1] / kRadians;
    const float look[3]{-std::sin(yaw) * std::cos(pitch), -std::sin(pitch), std::cos(yaw) * std::cos(pitch)};
    const bool has_block = sdk::world::hit_result(sdk::LocalPlayer::from_address(actor.address()), block) && block.block;
    float block_distance = kExtendedReach;
    if (has_block) {
        const double dx = block.point[0] - eye[0];
        const double dy = block.point[1] - eye[1];
        const double dz = block.point[2] - eye[2];
        block_distance = static_cast<float>(std::sqrt(dx * dx + dy * dy + dz * dz));
    }
    const auto self = sdk::entity::identifier_or(actor, {}).raw;
    std::array<targeting::Target, targeting::max_targets> targets{};
    const std::size_t count = targeting::living(actor.address(), targets);
    for (std::size_t index = 0; index < count; ++index) {
        float hit = 0.0F;
        if (targets[index].identifier != self &&
            ray_hits_box(eye, look, targets[index].low, targets[index].high, kExtendedReach, hit) &&
            hit < block_distance) {
            return Target::entity;
        }
    }
    return has_block ? Target::block : Target::none;
}

int material_tier(std::string_view name) {
    static constexpr std::pair<std::string_view, int> kTiers[]{{"wooden_", 0}, {"golden_", 0},  {"stone_", 1},
                                                               {"iron_", 2},   {"diamond_", 3}, {"netherite_", 4}};
    for (const auto& [prefix, tier] : kTiers) {
        if (name.starts_with(prefix)) {
            return tier;
        }
    }
    return -1;
}

bool is_sword(std::string_view name) {
    return name.ends_with("_sword");
}

bool is_axe(std::string_view name) {
    return name.ends_with("_axe");
}

float weapon_damage(std::string_view name) {
    const int tier = material_tier(name);
    if (tier < 0) {
        return 0.0F;
    }
    return static_cast<float>((is_sword(name) ? 5 : 4) + tier);
}

int best_slot(const AutoTool& tool, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    sdk::world::Hit hit;
    const Target target = crosshair(actor_ref, hit);
    int best = -1;
    float best_score = 1.0F;
    if (target == Target::block) {
        const std::uintptr_t block = sdk::world::block_at(sdk::LocalPlayer::from_address(actor), hit.x, hit.y, hit.z);
        std::array<float, kHotbarSlots> scores{};
        float hand = 1.0e9F;
        for (int slot = 0; slot < kHotbarSlots; ++slot) {
            sdk::actor::HeldItem item;
            const bool readable = sdk::actor::hotbar_item(actor_ref, slot, item);
            scores[slot] = sdk::actor::destroy_speed(actor_ref, block, slot);
            if (readable && is_sword(item.name)) {
                scores[slot] /= 2.0F;
            }
            hand = std::min(hand, scores[slot]);
        }
        best_score = hand * kBetterThanHand;
        for (int slot = 0; slot < kHotbarSlots; ++slot) {
            if (scores[slot] > best_score) {
                best_score = scores[slot];
                best = slot;
            }
        }
        return best;
    }
    if (target != Target::entity || !tool.swap_weapon()) {
        return -1;
    }
    for (int slot = 0; slot < kHotbarSlots; ++slot) {
        sdk::actor::HeldItem item;
        if (!sdk::actor::hotbar_item(actor_ref, slot, item) || item.count == 0 ||
            (!is_sword(item.name) && !is_axe(item.name))) {
            continue;
        }
        float score = weapon_damage(item.name);
        if (is_sword(item.name)) {
            score += 0.01F;
        }
        if (score > best_score) {
            best_score = score;
            best = slot;
        }
    }
    return best;
}

bool entity_hit(std::uintptr_t actor) {
    sdk::world::Hit hit;
    return crosshair(sdk::Actor::from_address(actor), hit) == Target::entity;
}

void tick(const AutoTool& tool, std::uintptr_t actor) {
    const auto actor_ref = sdk::Actor::from_address(actor);
    const int current = sdk::actor::selected_slot(actor_ref);
    int best = best_slot(tool, actor);
    if (tool.require_mouse_down() && !platform::input::held(platform::input::Action::attack)) {
        best = -1;
    }
    if (tool.only_while_sneaking() && !sneaking(actor_ref)) {
        best = -1;
    }
    if (state.swapped && tool.swap_back() && !state.swap_back_pending && best == -1 && state.original_slot != -1) {
        state.swap_back_pending = true;
        state.swap_back_timer.reset();
    }
    if (state.swap_back_pending) {
        if (state.swapped && state.swap_back_timer.passed(tool.swap_back_delay())) {
            if (state.original_slot != -1) {
                sdk::actor::select_slot(actor_ref, state.original_slot);
            }
            state.swapped = false;
            state.swap_back_pending = false;
            state.original_slot = -1;
        }
        return;
    }
    if (!state.swap_pending && best != -1 && best != current) {
        state.swap_pending = true;
        state.swap_timer.reset();
    }
    if (state.swap_pending) {
        bool should_swap = state.swap_timer.passed(tool.swap_to_delay());
        if (tool.swap_weapon() && tool.instant_swap() && entity_hit(actor)) {
            should_swap = true;
        }
        if (should_swap) {
            state.original_slot = state.original_slot == -1 ? current : state.original_slot;
            if (best != -1 && best != current) {
                sdk::actor::select_slot(actor_ref, best);
                state.swapped = true;
            }
            state.swap_pending = false;
        }
    }
}

void on_turn(sdk::LocalPlayer local_player_ref, float*) {
    const auto player = local_player_ref.address();
    auto* tool = client::feature::Manager::instance().find<AutoTool>();
    if (tool == nullptr || !tool->is_enabled()) {
        state = {};
        return;
    }
    if (rendering::is_menu_visible() || !rendering::is_game_cursor_locked() || !state.tick_timer.passed(kTickMs)) {
        return;
    }
    state.tick_timer.reset();
    tick(*tool, player);
}

void install() {
    local_player::listen_turn(&on_turn);
}

void remove() {
    state = {};
}

}

const Registration registration{install, nullptr, remove};

}
