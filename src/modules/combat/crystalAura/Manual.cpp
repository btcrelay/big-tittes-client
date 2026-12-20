#include "modules/combat/crystalAura/Modes.hpp"

#include "modules/misc/clutch/Planner.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/network/RemoveActor.hpp"
#include "platform/Input.hpp"
#include "rendering/Overlay.hpp"

#include <limits>

namespace bigtittes::engine::hook::impl::crystal_aura {
namespace {

constexpr double kInfinity = std::numeric_limits<double>::infinity();
// rayTraceScreenCenter's reach
constexpr double kScreenReach = 5.0;
constexpr ImU32 kDefaultColor = IM_COL32(255, 0, 0, 25);
constexpr ImU32 kSafeColor = IM_COL32(0, 255, 255, 25);
constexpr ImU32 kPlacingColor = IM_COL32(0, 0, 255, 25);
// computeCrystalHitVec's facing order: up, down, north, south, west, east
constexpr int kCrystalFaces[6]{1, 0, 2, 3, 4, 5};

bool timer_passed(Clock::time_point from, double milliseconds) {
    return std::chrono::duration<double, std::milli>(Clock::now() - from).count() >= milliseconds;
}

}

void Manual::reset_obsidian() {
    obsidian_slot_ = -1;
    obsidian_support_.reset();
    obsidian_facing_ = -1;
    obsidian_placed_ = false;
}

void Manual::reset_state() {
    state_ = State::idle;
    target_.reset();
    tracked_.reset();
    crystal_slot_ = -1;
    saved_slot_ = -1;
    pending_remove_.reset();
    reset_obsidian();
    action_from_ = Clock::now();
}

void Manual::release_rotation(std::uintptr_t player) {
    turn_.reset();
    rendering::set_game_input_held(false);
    if (saved_slot_ != -1) {
        if (player != 0) {
            sdk::actor::select_slot(sdk::Actor::from_address(player), saved_slot_);
        }
        saved_slot_ = -1;
    }
}

void Manual::clear(std::uintptr_t player) {
    release_rotation(player);
    reset_state();
}

void Manual::set_state(std::uintptr_t player, State state) {
    if (state_ == state) {
        return;
    }
    state_ = state;
    if (state == State::idle) {
        target_.reset();
        tracked_.reset();
        crystal_slot_ = -1;
        release_rotation(player);
    }
}

void Manual::select(std::uintptr_t player, int slot) {
    const int selected = sdk::actor::selected_slot(sdk::Actor::from_address(player));
    if (selected != slot) {
        if (saved_slot_ == -1) {
            saved_slot_ = selected;
        }
        sdk::actor::select_slot(sdk::Actor::from_address(player), slot);
    }
}

std::optional<std::uint32_t> Manual::crystal_above(const Context& context, const Pos& base) const {
    const Box search{{static_cast<double>(base.x), base.y + 1.0, static_cast<double>(base.z)},
                     {base.x + 1.0, base.y + 3.0, base.z + 1.0}};
    for (const Entity* entity : entities_in(context, search)) {
        if (entity->crystal) {
            return entity->identifier;
        }
    }
    return std::nullopt;
}

bool Manual::can_place_above(Context& context, const Pos& base) const {
    World& world = *context.world;
    if (!world.replaceable(base.up()) || !world.replaceable(base.up().up())) {
        return false;
    }
    const Box placement{{static_cast<double>(base.x), base.y + 1.0, static_cast<double>(base.z)},
                        {base.x + 1.0, base.y + 3.0, base.z + 1.0}};
    // markCollidingEntity: anything collidable, crystals included
    return entities_in(context, placement).empty();
}

bool Manual::has_space(Context& context, const Pos& target) const {
    World& world = *context.world;
    return world.replaceable(target) && world.replaceable(target.up()) && world.replaceable(target.up().up());
}

bool Manual::alive_crystal(const Context& context) const {
    return tracked_ && context.find(*tracked_) != nullptr;
}

bool Manual::acquire(Context& context, const logic::block_in::Hit& hit) {
    if (!hit.block) {
        return false;
    }
    World& world = *context.world;
    if (crystal_base(world, hit.pos)) {
        crystal_slot_ = sdk::actor::selected_slot(sdk::Actor::from_address(context.player));
        const auto crystal = crystal_above(context, hit.pos);
        target_ = hit.pos;
        if (crystal) {
            tracked_ = crystal;
            set_state(context.player, State::breaking_crystal);
        } else if (can_place_above(context, hit.pos)) {
            set_state(context.player, State::placing_crystal);
        } else {
            target_.reset();
            return false;
        }
        return true;
    }
    return false;
}

void Manual::placing_crystal(const CrystalAura& aura, Context& context) {
    if (!can_place_above(context, *target_)) {
        clear(context.player);
        return;
    }
    if (!timer_passed(action_from_, aura.delay())) {
        return;
    }
    if (const auto existing = crystal_above(context, *target_)) {
        tracked_ = existing;
        set_state(context.player, State::breaking_crystal);
        return;
    }
    select(context.player, crystal_slot_);
    if (aura.aims() && !turn_) {
        return;
    }
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);
    const RayHit crosshair = normal_reach(context, yaw, pitch);
    if (crosshair.kind == RayHit::Kind::entity && crosshair.entity->crystal) {
        tracked_ = crosshair.entity->identifier;
        set_state(context.player, State::breaking_crystal);
        return;
    }
    if (crosshair.kind == RayHit::Kind::block && crosshair.pos == *target_) {
        (void)use_on(context.player, crosshair.pos, crosshair.face);
        set_state(context.player, State::breaking_crystal);
    }
}

void Manual::breaking_crystal(const CrystalAura& aura, Context& context) {
    if (!alive_crystal(context)) {
        tracked_.reset();
        if (const auto crystal = crystal_above(context, *target_)) {
            tracked_ = crystal;
        } else {
            set_state(context.player, State::placing_crystal);
            action_from_ = Clock::now();
            return;
        }
    }
    const Entity* crystal = context.find(*tracked_);
    if (!self_damage_safe(context, crystal->feet, aura.anti_suicide(), aura.max_self_damage())) {
        clear(context.player);
        return;
    }
    if (aura.aims() && !turn_) {
        return;
    }
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);
    const RayHit crosshair = normal_reach(context, yaw, pitch);
    if (crosshair.kind == RayHit::Kind::entity && crosshair.entity->crystal) {
        const bool rapid = aura.optimization() == CrystalAura::Optimization::rapid_fire;
        const Pos base = *target_;
        // attacked() hears it through the GameMode hook and moves on to placing, like the attack packet did
        attack_entity(context.player, *crosshair.entity);
        if (rapid) {
            (void)use_on(context.player, base, 1);
        }
    }
}

void Manual::placing_obsidian(Context& context) {
    if (!obsidian_support_ || obsidian_facing_ == -1) {
        clear(context.player);
        return;
    }
    sdk::actor::HeldItem item;
    if (obsidian_slot_ == -1 || !sdk::actor::hotbar_item(sdk::Actor::from_address(context.player), obsidian_slot_, item) ||
        item.name.find("obsidian") == std::string::npos) {
        obsidian_slot_ = find_obsidian_slot(context.player);
        if (obsidian_slot_ == -1) {
            clear(context.player);
            return;
        }
    }
    World& world = *context.world;
    if (!world.replaceable(*target_)) {
        if (crystal_base(world, *target_)) {
            obsidian_support_.reset();
            obsidian_facing_ = -1;
            obsidian_placed_ = false;
            if (crystal_slot_ != -1) {
                sdk::actor::select_slot(sdk::Actor::from_address(context.player), crystal_slot_);
            }
            set_state(context.player, State::placing_crystal);
        } else {
            clear(context.player);
        }
        return;
    }
    select(context.player, obsidian_slot_);
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);
    const RayHit crosshair = normal_reach(context, yaw, pitch);
    if (crosshair.kind == RayHit::Kind::block && crosshair.pos == *obsidian_support_ && crosshair.face == obsidian_facing_) {
        (void)use_on(context.player, crosshair.pos, crosshair.face);
        obsidian_placed_ = true;
    }
}

void Manual::tick(const CrystalAura& aura, Context& context) {
    if (!platform::input::held(platform::input::Action::use)) {
        if (state_ != State::idle || target_ || tracked_) {
            clear(context.player);
        }
        return;
    }
    if (!holding_crystal(context.player) && state_ != State::placing_obsidian) {
        if (state_ != State::idle || target_ || tracked_) {
            clear(context.player);
        }
        return;
    }
    const auto hit = logic::clutch::trace(*context.world, context.eye(), context.view.yaw, context.view.pitch, kScreenReach);
    if (state_ == State::idle && !acquire(context, hit)) {
        // Place obsidian: the hovered surface gets an obsidian block first when it can hold a crystal
        if (!aura.place_obsidian() || !hit.block || find_obsidian_slot(context.player) == -1 ||
            context.world->replaceable(hit.pos)) {
            return;
        }
        const Pos placement = hit.pos.offset(hit.face);
        if (!has_space(context, placement)) {
            return;
        }
        crystal_slot_ = sdk::actor::selected_slot(sdk::Actor::from_address(context.player));
        obsidian_slot_ = find_obsidian_slot(context.player);
        obsidian_support_ = hit.pos;
        obsidian_facing_ = hit.face;
        obsidian_placed_ = false;
        target_ = placement;
        set_state(context.player, State::placing_obsidian);
    }
    if (target_ && state_ != State::placing_obsidian && !crystal_base(*context.world, *target_)) {
        clear(context.player);
        return;
    }
    // switchHoveredTarget: with Place obsidian on, a newly hovered base or surface takes over
    if (state_ != State::idle && aura.place_obsidian() && hit.block) {
        const bool on_target = target_ && hit.pos == *target_;
        const bool on_support = state_ == State::placing_obsidian && obsidian_support_ && hit.pos == *obsidian_support_;
        if (!on_target && !on_support) {
            const int current_crystal_slot = crystal_slot_;
            if (crystal_base(*context.world, hit.pos)) {
                const auto crystal = crystal_above(context, hit.pos);
                if (crystal || can_place_above(context, hit.pos)) {
                    release_rotation(context.player);
                    reset_obsidian();
                    tracked_ = crystal;
                    crystal_slot_ = current_crystal_slot;
                    target_ = hit.pos;
                    set_state(context.player, crystal ? State::breaking_crystal : State::placing_crystal);
                }
            } else if (!context.world->replaceable(hit.pos) && find_obsidian_slot(context.player) != -1) {
                const Pos placement = hit.pos.offset(hit.face);
                if (has_space(context, placement)) {
                    release_rotation(context.player);
                    reset_obsidian();
                    tracked_.reset();
                    crystal_slot_ = current_crystal_slot;
                    obsidian_slot_ = find_obsidian_slot(context.player);
                    obsidian_support_ = hit.pos;
                    obsidian_facing_ = hit.face;
                    obsidian_placed_ = false;
                    target_ = placement;
                    set_state(context.player, State::placing_obsidian);
                }
            }
        }
    }
    if (state_ != State::placing_obsidian && !holding_crystal(context.player)) {
        clear(context.player);
        return;
    }
    if (state_ != State::placing_obsidian) {
        crystal_slot_ = sdk::actor::selected_slot(sdk::Actor::from_address(context.player));
    }
    if (state_ != State::idle) {
        // the reference lets go of the use key: the game's own held right click would place on its own
        rendering::set_game_input_held(true);
    }
    switch (state_) {
    case State::breaking_crystal:
        breaking_crystal(aura, context);
        break;
    case State::placing_crystal:
        placing_crystal(aura, context);
        break;
    case State::placing_obsidian:
        placing_obsidian(context);
        break;
    case State::idle:
        break;
    }
}

void Manual::post_tick(const CrystalAura& aura, Context& context) {
    if (pending_remove_) {
        (void)sdk::network::remove_client_actor(*pending_remove_);
        pending_remove_.reset();
    }
    if (state_ == State::idle || !target_) {
        return;
    }
    if (!aura.aims()) {
        turn_.reset();
        return;
    }
    const Vec eye = context.eye();
    const Pos base = *target_;
    const Vec above{base.x + 0.5, base.y + 1.0, base.z + 0.5};
    if (state_ == State::breaking_crystal && alive_crystal(context)) {
        const auto& box = context.find(*tracked_)->box;
        const Vec center{(box.low[0] + box.high[0]) * 0.5, (box.low[1] + box.high[1]) * 0.5,
                         (box.low[2] + box.high[2]) * 0.5};
        aim(turn_, context.view, eye, blend_aim(center, nearest_point(eye, box), aura.aim_accuracy()), aura.aim_speed(),
            aura.silent_aim());
    } else if (state_ == State::breaking_crystal) {
        aim(turn_, context.view, eye, above, aura.aim_speed(), aura.silent_aim());
    } else if (state_ == State::placing_crystal) {
        float yaw = 0.0F;
        float pitch = 0.0F;
        managed_look(turn_, context.view, yaw, pitch);
        std::optional<Vec> point;
        for (const int facing : kCrystalFaces) {
            point = logic::clutch::closest_hit_point(*context.world, eye, {base, facing}, yaw, pitch, kInfinity);
            if (point) {
                break;
            }
        }
        aim(turn_, context.view, eye, point ? blend_aim(above, *point, aura.aim_accuracy()) : above,
            aura.aim_speed(), aura.silent_aim());
    } else if (state_ == State::placing_obsidian && obsidian_support_ && obsidian_facing_ != -1) {
        float yaw = 0.0F;
        float pitch = 0.0F;
        managed_look(turn_, context.view, yaw, pitch);
        const auto hit = logic::clutch::closest_hit_point(*context.world, eye, {*obsidian_support_, obsidian_facing_}, yaw,
                                                          pitch, kInfinity);
        const Pos& support = *obsidian_support_;
        const Pos offset = Pos{0, 0, 0}.offset(obsidian_facing_);
        const Vec fallback{support.x + 0.5 + offset.x * 0.5, support.y + 0.5 + offset.y * 0.5, support.z + 0.5 + offset.z * 0.5};
        aim(turn_, context.view, eye, hit ? blend_aim(fallback, *hit, aura.aim_accuracy()) : fallback,
            aura.aim_speed(), aura.silent_aim());
    }
}

void Manual::attacked(const CrystalAura& aura, std::uintptr_t player, const Attacked& attack) {
    if (state_ == State::breaking_crystal && attack.crystal) {
        if (aura.optimization() == CrystalAura::Optimization::predict && !singleplayer(player) && attack.unique_id != 0) {
            pending_remove_ = attack.unique_id;
        }
        tracked_.reset();
        set_state(player, State::placing_crystal);
        action_from_ = Clock::now();
    }
}

CrystalAura::Shown Manual::shown(const CrystalAura& aura, Context& context) const {
    CrystalAura::Shown shown;
    if (state_ == State::idle || !target_ || !platform::input::held(platform::input::Action::use)) {
        return shown;
    }
    shown.block = std::array<int, 3>{target_->x, target_->y, target_->z};
    // computeRenderColor: blue while the obsidian goes down, cyan when the explosion would be safe, red otherwise
    ImU32 color = kDefaultColor;
    if (state_ == State::placing_obsidian) {
        color = kPlacingColor;
    } else if (holding_crystal(context.player) && crystal_base(*context.world, *target_) &&
               !(state_ == State::placing_crystal && !can_place_above(context, *target_))) {
        const Vec explosion = state_ == State::breaking_crystal && alive_crystal(context)
                                  ? context.find(*tracked_)->feet
                                  : Vec{target_->x + 0.5, target_->y + 1.0, target_->z + 0.5};
        color = self_damage_safe(context, explosion, aura.anti_suicide(), aura.max_self_damage()) ? kSafeColor
                                                                                                   : kDefaultColor;
    }
    shown.block_color = color;
    return shown;
}

}
