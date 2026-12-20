#include "modules/combat/crystalAura/Modes.hpp"

#include "engine/hook/targeting/Targets.hpp"
#include "modules/misc/clutch/Planner.hpp"
#include "engine/sdk/actor/Attributes.hpp"
#include "engine/sdk/actor/Inventory.hpp"
#include "engine/sdk/actor/NameTag.hpp"
#include "engine/sdk/entity/Lookup.hpp"
#include "engine/sdk/network/RemoveActor.hpp"
#include "engine/sdk/world/Block.hpp"

#include <algorithm>
#include <array>
#include <cmath>
#include <limits>

namespace bigtittes::engine::hook::impl::crystal_aura {
namespace {

using logic::block_in::opposite;

constexpr std::uint32_t kIsDead = sdk::entity::type_hash("IsDeadFlagComponent");
constexpr auto kTargetMemory = std::chrono::milliseconds(1200);
constexpr double kCollisionMargin = 0.1;
constexpr double kInfinity = std::numeric_limits<double>::infinity();
constexpr float kRadians = 57.29577951F;

constexpr ImU32 kAttackColor = IM_COL32(255, 0, 0, 25);
constexpr ImU32 kPlaceCrystalColor = IM_COL32(0, 255, 255, 25);
constexpr ImU32 kObsidianColor = IM_COL32(0, 0, 255, 25);

int status_priority(const std::optional<std::string>& status) {
    if (!status) {
        return 0;
    }
    if (*status == "low eff") {
        return 6;
    }
    if (*status == "blocked" || *status == "out range" || *status == "no place") {
        return 5;
    }
    if (*status == "no candidate") {
        return 4;
    }
    if (*status == "no placement block") {
        return 3;
    }
    if (*status == "no target") {
        return 2;
    }
    return 1;
}

// RotationUtil.a: the whole degrees between our yaw and the direction to the entity
int yaw_angle(const Context& context, const Entity& entity) {
    const double dx = entity.feet.x - context.view.x;
    const double dz = entity.feet.z - context.view.z;
    const float wanted = static_cast<float>(std::atan2(-dx, dz)) * kRadians;
    return static_cast<int>(std::abs(std::remainder(wanted - context.view.yaw, 360.0F)));
}

double feet_distance(const Context& context, const Entity& entity) {
    return distance({context.view.x, context.view.y, context.view.z}, entity.feet);
}

float health_of(sdk::Actor player, std::uint32_t identifier) {
    const auto health = sdk::actor::attribute(sdk::actor::actor_of(player, identifier), sdk::actor::Attribute::health);
    return health ? health->current : 20.0F;
}

// the block as the game has it right now, past this tick's cached reads
std::string live_block(std::uintptr_t player, const Pos& pos) {
    const std::uintptr_t block = sdk::world::block_at(sdk::LocalPlayer::from_address(player), pos.x, pos.y, pos.z);
    return block == 0 ? std::string() : sdk::world::block_name(block);
}

Box crystal_search_box(const Face& face) {
    const double x = face.pos.x;
    const double y = face.pos.y + 1;
    const double z = face.pos.z;
    return {{x - 0.5, y, z - 0.5}, {x + 0.5, y + 2.0, z + 0.5}};
}

std::vector<const Entity*> crystals_in(const Context& context, const Box& box) {
    std::vector<const Entity*> out;
    for (const Entity* entity : entities_in(context, box)) {
        if (entity->crystal) {
            out.push_back(entity);
        }
    }
    return out;
}

}

void Auto::invalidate() {
    current_.reset();
    placement_sent_ = false;
}

void Auto::remember(std::optional<std::uint32_t> target) {
    if (target) {
        last_target_ = target;
        last_target_at_ = Clock::now();
    }
}

bool Auto::alive(const Context& context, std::optional<std::uint32_t> identifier) const {
    if (!identifier) {
        return false;
    }
    const Entity* entity = context.find(*identifier);
    if (entity == nullptr) {
        return false;
    }
    const std::uintptr_t actor = sdk::actor::actor_of(sdk::Actor::from_address(context.player), *identifier).address();
    return actor != 0 && !sdk::entity::has_component(sdk::Actor::from_address(actor), kIsDead) && health_of(sdk::Actor::from_address(context.player), *identifier) > 0.0F;
}

const Entity* Auto::active_target(const Context& context) const {
    if (alive(context, target_)) {
        return context.find(*target_);
    }
    if (alive(context, last_target_) && Clock::now() - last_target_at_ <= kTargetMemory) {
        return context.find(*last_target_);
    }
    return nullptr;
}

void Auto::reset(std::uintptr_t player) {
    remember(target_);
    target_.reset();
    current_.reset();
    placement_sent_ = false;
    attacked_last_tick_ = false;
    attacked_ = false;
    delay_from_ = Clock::now();
    turn_.reset();
    if (previous_slot_ != -1) {
        if (player != 0) {
            sdk::actor::select_slot(sdk::Actor::from_address(player), previous_slot_);
        }
        previous_slot_ = -1;
    }
}

void Auto::release(std::uintptr_t player) {
    turn_.reset();
    if (previous_slot_ != -1) {
        if (player != 0) {
            sdk::actor::select_slot(sdk::Actor::from_address(player), previous_slot_);
        }
        previous_slot_ = -1;
    }
    target_.reset();
    current_.reset();
    placement_sent_ = false;
    attacked_last_tick_ = false;
    attacked_ = false;
    delay_from_ = Clock::now();
}

void Auto::world_change(std::uintptr_t player) {
    release(player);
    target_.reset();
    last_target_.reset();
    last_target_at_ = {};
    low_efficiency_ = false;
    status_.reset();
    current_.reset();
    placement_sent_ = false;
}

bool Auto::valid_target(const CrystalAura& aura, Context& context, const Entity& entity) const {
    if (entity.identifier == context.self || entity.crystal || !alive(context, entity.identifier)) {
        return false;
    }
    if (feet_distance(context, entity) > aura.range()) {
        return false;
    }
    if (yaw_angle(context, entity) > static_cast<int>(aura.max_angle()) / 2) {
        return false;
    }
    if (targeting::is_friend(context.player, entity.identifier)) {
        return false;
    }
    targeting::Target target;
    target.identifier = entity.identifier;
    target.player = entity.player;
    for (int axis = 0; axis < 3; ++axis) {
        target.low[axis] = static_cast<float>(entity.box.low[axis]);
        target.high[axis] = static_cast<float>(entity.box.high[axis]);
    }
    target.position[0] = static_cast<float>(entity.feet.x);
    target.position[1] = static_cast<float>(entity.feet.y);
    target.position[2] = static_cast<float>(entity.feet.z);
    const Vec eye = context.eye();
    const float eye_point[3]{static_cast<float>(eye.x), static_cast<float>(eye.y), static_cast<float>(eye.z)};
    return targeting::allowed(context.player, target, aura.target_filter(), eye_point);
}

void Auto::update_target(const CrystalAura& aura, Context& context) {
    if (freecam_on()) {
        return;
    }
    std::vector<const Entity*> candidates;
    for (const Entity& entity : context.entities) {
        if (valid_target(aura, context, entity)) {
            candidates.push_back(&entity);
        }
    }
    const auto by_distance = [&](const Entity* a, const Entity* b) {
        return feet_distance(context, *a) < feet_distance(context, *b);
    };
    switch (aura.target_mode()) {
    case CrystalAura::TargetMode::yaw:
        std::stable_sort(candidates.begin(), candidates.end(), [&](const Entity* a, const Entity* b) {
            return yaw_angle(context, *a) < yaw_angle(context, *b);
        });
        break;
    case CrystalAura::TargetMode::distance:
        std::stable_sort(candidates.begin(), candidates.end(), by_distance);
        break;
    case CrystalAura::TargetMode::armor:
        std::stable_sort(candidates.begin(), candidates.end(), [&](const Entity* a, const Entity* b) {
            if (a->player && b->player) {
                return targeting::armor_value(context.player, a->identifier) <
                       targeting::armor_value(context.player, b->identifier);
            }
            return by_distance(a, b);
        });
        break;
    case CrystalAura::TargetMode::health:
        std::stable_sort(candidates.begin(), candidates.end(), [&](const Entity* a, const Entity* b) {
            return health_of(sdk::Actor::from_address(context.player), a->identifier) < health_of(sdk::Actor::from_address(context.player), b->identifier);
        });
        break;
    }
    if (!candidates.empty()) {
        target_ = candidates.front()->identifier;
        remember(target_);
    } else {
        reset(context.player);
    }
}

float Auto::damage_efficiency(const CrystalAura& aura, Context& context, const Entity& target, const Vec& explosion) {
    if (!target.player) {
        return efficiency(*context.world, explosion, target.feet, target.box);
    }
    const bool lift = aura.predict_attack_velocity() && attacked_ && target_ && target.identifier == *target_;
    std::optional<logic::clutch::Body>& body = predicted_[0];
    if (!body) {
        body = predict(context, target, lift, false);
    }
    return efficiency(*context.world, explosion, {body->x, body->y, body->z}, body->box());
}

bool Auto::would_intersect(const CrystalAura& aura, Context& context, const Entity& target, const Face& face) {
    const double x = face.pos.x;
    const double y = face.pos.y + 1;
    const double z = face.pos.z;
    const Box crystal{{x, y, z}, {x + 1.0, y + 2.0, z + 1.0}};
    bool hit = intersects(target.box, crystal);
    if (target.player) {
        const bool lift = aura.predict_attack_velocity() && attacked_ && target_ && target.identifier == *target_;
        std::optional<logic::clutch::Body>& body = predicted_[1];
        if (!body) {
            body = predict(context, target, lift, true);
        }
        hit = hit || intersects(body->box(), crystal);
    }
    return hit;
}

bool Auto::safe(const CrystalAura& aura, Context& context, const Vec& explosion) const {
    return self_damage_safe(context, explosion, aura.anti_suicide(), aura.max_self_damage());
}

bool Auto::has_placement_path(Context& context, const Face& face) const {
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);
    const Vec eye = context.eye();
    return logic::clutch::face_visible(eye, face.pos, face.facing) &&
           logic::clutch::closest_hit_point(*context.world, eye, {face.pos, face.facing}, yaw, pitch, kInfinity);
}

bool Auto::has_computed_hit(Context& context, const Face& face) const {
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);
    return logic::clutch::closest_hit_point(*context.world, context.eye(), {face.pos, face.facing}, yaw, pitch, kInfinity)
        .has_value();
}

void Auto::click_use(Context& context, const RayHit& hit) {
    const bool used = use_slot_ != -1 ? use_from(context.player, use_slot_, hit.pos, hit.face)
                                      : use_on(context.player, hit.pos, hit.face);
    if (used && current_ &&
        (current_->action == Action::placing_obsidian || current_->action == Action::placing_crystal)) {
        placement_sent_ = true;
        if (current_->action == Action::placing_obsidian) {
            obsidian_sent_at_ = Clock::now();
        }
    }
}

void Auto::validate_action(const CrystalAura& aura, Context& context) {
    if (!current_ || (aura.aims() && !turn_) ||
        (current_->action == Action::placing_obsidian && placement_sent_)) {
        return;
    }
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);
    const RayHit crosshair = normal_reach(context, yaw, pitch);
    Action action = current_->action;
    const Face face = current_->face;
    const Vec eye = context.eye();
    const Vec point = interaction_point(face);
    if (distance(eye, point) > 4.0) {
        const Vec now{context.view.x, point.y, context.view.z};
        const Vec before{context.previous.x, point.y, context.previous.z};
        const double current_distance = distance(now, point);
        if (current_distance >= distance(before, point) || current_distance > 4.5) {
            invalidate();
        }
        return;
    }

    if (action == Action::placing_obsidian) {
        const Box placement{{static_cast<double>(face.pos.x), face.pos.y + 1.0, static_cast<double>(face.pos.z)},
                            {face.pos.x + 1.0, face.pos.y + 2.0, face.pos.z + 1.0}};
        if (!entities_in(context, placement).empty()) {
            invalidate();
            return;
        }
        if (crosshair.kind == RayHit::Kind::block) {
            const Face hit_side{crosshair.pos, crosshair.face};
            const bool replaceable_hit = context.world->replaceable(crosshair.pos);
            const Face adjacent_side{crosshair.pos.offset(opposite(crosshair.face)), crosshair.face};
            if (hit_side == face || (replaceable_hit && adjacent_side == face)) {
                click_use(context, crosshair);
            } else if (!logic::clutch::face_visible(eye, face.pos, face.facing) && !has_computed_hit(context, face)) {
                invalidate();
            }
        }
        return;
    }

    if (action == Action::placing_crystal) {
        const Box crystal_box{{static_cast<double>(face.pos.x), static_cast<double>(face.pos.y), static_cast<double>(face.pos.z)},
                              {face.pos.x + 1.0, face.pos.y + 2.0, face.pos.z + 1.0}};
        const auto inside_box = entities_in(context, crystal_box);
        const Entity* target = target_ ? context.find(*target_) : nullptr;
        if (!inside_box.empty() && target != nullptr && would_intersect(aura, context, *target, face)) {
            const Entity* crystal = nullptr;
            for (const Entity* entity : inside_box) {
                if (entity->crystal) {
                    crystal = entity;
                }
            }
            if (crystal != nullptr && inside_box.size() == 1) {
                current_->action = Action::attacking_crystal;
            } else {
                invalidate();
            }
            return;
        }
        if (crosshair.kind == RayHit::Kind::block) {
            if (face == Face{crosshair.pos, crosshair.face}) {
                click_use(context, crosshair);
            } else if (!has_placement_path(context, face)) {
                invalidate();
            }
        } else if (crosshair.kind == RayHit::Kind::entity && crosshair.entity->crystal) {
            current_->action = Action::attacking_crystal;
            action = Action::attacking_crystal;
        } else if (!has_placement_path(context, face)) {
            invalidate();
        }
    }

    if (action == Action::attacking_crystal && current_) {
        if (!alive(context, target_)) {
            invalidate();
            return;
        }
        if (crosshair.kind == RayHit::Kind::entity && crosshair.entity->crystal) {
            const bool rapid = aura.optimization() == CrystalAura::Optimization::rapid_fire &&
                               current_->damage >= aura.rapid_min_efficiency() / 100.0;
            const Face base = current_->face;
            // the attack reaches attacked() through the GameMode hook, which drops the action like the packet did
            attack_entity(context.player, *crosshair.entity);
            // rapid fire: the use goes out in the same tick, onto the base the crystal stood on
            if (rapid && use_slot_ != -1) {
                (void)use_from(context.player, crystal_slot_, base.pos, 1);
            } else if (rapid) {
                (void)use_on(context.player, base.pos, 1);
            }
        }
    }
}

std::optional<Auto::Candidate> Auto::find_action(const CrystalAura& aura, Context& context, double range) {
    const int y = static_cast<int>(std::floor(context.view.y));
    if (auto found = find_at_level(aura, context, range, y)) {
        return found;
    }
    const auto level_status = status_;
    if (auto found = find_at_level(aura, context, range, y + 1)) {
        return found;
    }
    if (status_priority(level_status) > status_priority(status_)) {
        status_ = level_status;
    }
    return std::nullopt;
}

std::optional<Auto::Candidate> Auto::find_at_level(const CrystalAura& aura, Context& context, double range, int search_y) {
    const Entity* target = target_ ? context.find(*target_) : nullptr;
    if (target == nullptr) {
        low_efficiency_ = false;
        status_.reset();
        return std::nullopt;
    }
    World& world = *context.world;
    const Vec eye = context.eye();
    const int player_x = static_cast<int>(std::floor(context.view.x));
    const int player_z = static_cast<int>(std::floor(context.view.z));
    std::optional<Candidate> best_direct;
    std::optional<Candidate> best_obsidian;
    bool found_base = false;
    float best_direct_efficiency = 0.0F;
    float best_obsidian_efficiency = 0.0F;
    const double minimum = static_cast<int>(aura.min_efficiency()) / 100.0;
    Search search;
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);

    const int obsidian_slot = find_obsidian_slot(context.player);
    const bool can_place_obsidian = aura.auto_obsidian() && obsidian_slot != -1;
    const int radius = static_cast<int>(range);
    if (aura.auto_obsidian() && !can_place_obsidian) {
        search.no_placement = true;
    } else if (!aura.auto_obsidian()) {
        for (int x = player_x - radius; x <= player_x + radius && !found_base; ++x) {
            for (int z = player_z - radius; z <= player_z + radius && !found_base; ++z) {
                found_base = crystal_base(world, {x, search_y, z});
            }
        }
    }
    const double target_dx = target->feet.x - context.view.x;
    const double target_dz = target->feet.z - context.view.z;
    const bool target_close = feet_distance(context, *target) <= 1.75;

    for (int pass = 0; pass < 2; ++pass) {
        const bool toward_target = pass == 0 && !target_close;
        for (int x = player_x - radius; x <= player_x + radius; ++x) {
            for (int z = player_z - radius; z <= player_z + radius; ++z) {
                if (x == player_x && z == player_z) {
                    continue;
                }
                if (toward_target && target_dx * (x - context.view.x) + target_dz * (z - context.view.z) < 0.0) {
                    continue;
                }

                // a crystal already standing here gets broken first
                const Box crystal_search{{x - kCollisionMargin, search_y + 1.0, z - kCollisionMargin},
                                         {x + 1.0 + kCollisionMargin, search_y + 3.0, z + 1.0 + kCollisionMargin}};
                for (const Entity* crystal : crystals_in(context, crystal_search)) {
                    const Vec position = crystal->feet;
                    if (distance(eye, position) > 4.0 || !inside(position.x, x, x + 1.0) ||
                        !inside(position.z, z, z + 1.0) || !safe(aura, context, position)) {
                        continue;
                    }
                    const float found_efficiency = damage_efficiency(aura, context, *target, position);
                    Box contracted = crystal->box;
                    contracted.low[0] += 0.01;
                    contracted.high[0] -= 0.01;
                    contracted.low[2] += 0.01;
                    contracted.high[2] -= 0.01;
                    const Vec nearest = nearest_point(eye, contracted);
                    if (distance(eye, nearest) > 3.5) {
                        const Vec now{context.view.x, nearest.y, context.view.z};
                        const Vec before{context.previous.x, nearest.y, context.previous.z};
                        if (distance(now, nearest) >= distance(before, nearest)) {
                            search.out_of_range = true;
                            continue;
                        }
                    }
                    const RayHit seen = trace_segment(context, eye, nearest);
                    if (seen.kind != RayHit::Kind::entity || seen.entity->identifier != crystal->identifier) {
                        continue;
                    }
                    Candidate candidate;
                    candidate.face = {{x, search_y, z}, 1};
                    candidate.position = position;
                    candidate.damage = found_efficiency;
                    candidate.action = Action::attacking_crystal;
                    candidate.crystal = crystal->identifier;
                    return candidate;
                }

                const Pos candidate_pos{x, search_y, z};
                const bool has_base = crystal_base(world, candidate_pos);
                if (has_base) {
                    found_base = true;
                }
                if (!world.replaceable(candidate_pos.up())) {
                    search.blocked = true;
                    continue;
                }
                const bool needs_obsidian = can_place_obsidian && world.replaceable(candidate_pos);
                if (!has_base && !needs_obsidian) {
                    continue;
                }

                const int x_offset = x - player_x;
                const int z_offset = z - player_z;
                const int x_facing = x_offset > 0 ? 5 : (x_offset < 0 ? 4 : -1);
                const int z_facing = z_offset > 0 ? 3 : (z_offset < 0 ? 2 : -1);
                const std::array<int, 3> preferred{0, x_facing, z_facing};
                std::optional<Pos> clicked;
                int placement_facing = -1;
                if (needs_obsidian) {
                    for (const int direction : preferred) {
                        if (direction == -1) {
                            continue;
                        }
                        const Pos adjacent = candidate_pos.offset(direction);
                        if (world.replaceable(adjacent) || !world.replaceable(candidate_pos)) {
                            continue;
                        }
                        clicked = adjacent;
                        placement_facing = opposite(direction);
                        break;
                    }
                } else {
                    clicked = candidate_pos;
                    for (const int direction : preferred) {
                        if (direction == -1) {
                            continue;
                        }
                        const Pos facing_block = candidate_pos.offset(opposite(direction));
                        if (world.replaceable(candidate_pos) || !world.replaceable(facing_block)) {
                            continue;
                        }
                        placement_facing = opposite(direction);
                        break;
                    }
                }
                if (placement_facing == -1 || !clicked) {
                    search.no_placement = true;
                    continue;
                }

                const Face explosion_face{candidate_pos, placement_facing};
                const Face click_face{*clicked, placement_facing};
                const Vec point = interaction_point(explosion_face);
                if (distance(eye, point) > 4.0) {
                    const Vec now{context.view.x, point.y, context.view.z};
                    const Vec before{context.previous.x, point.y, context.previous.z};
                    if (distance(now, point) < distance(before, point)) {
                        continue;
                    }
                    search.out_of_range = true;
                    continue;
                }

                if (has_base) {
                    const float found_efficiency = damage_efficiency(aura, context, *target, point);
                    if (found_efficiency > 0.0F && found_efficiency < minimum) {
                        search.low_efficiency = true;
                    }
                    if (!safe(aura, context, point) || found_efficiency < minimum ||
                        found_efficiency <= best_direct_efficiency) {
                        continue;
                    }
                    const Box placement{{x - kCollisionMargin, search_y + 1.0, z - kCollisionMargin},
                                        {x + 1.0 + kCollisionMargin, search_y + 2.0, z + 1.0 + kCollisionMargin}};
                    if (!entities_in(context, placement).empty()) {
                        search.blocked = true;
                        continue;
                    }
                    if (!logic::clutch::face_visible(eye, candidate_pos, placement_facing)) {
                        search.out_of_range = true;
                        continue;
                    }
                    const auto hit = logic::clutch::closest_hit_point(world, eye, {candidate_pos, placement_facing},
                                                                      yaw, pitch, kInfinity);
                    if (!hit || distance(eye, *hit) > range) {
                        search.out_of_range = true;
                        continue;
                    }
                    const RayHit seen = trace_segment(context, eye, *hit);
                    if (seen.kind != RayHit::Kind::block || !(seen.pos == candidate_pos)) {
                        search.out_of_range = true;
                        continue;
                    }
                    best_direct_efficiency = found_efficiency;
                    best_direct = Candidate{click_face, point, found_efficiency};
                    continue;
                }

                const Pos support{x, search_y - 1, z};
                if (world.replaceable(support)) {
                    search.no_placement = true;
                    continue;
                }
                const Vec crystal_point{point.x, point.y + 1.0, point.z};
                if (distance(eye, crystal_point) > 4.0) {
                    const Vec now{context.view.x, crystal_point.y - 1.0, context.view.z};
                    const Vec before{context.previous.x, crystal_point.y - 1.0, context.previous.z};
                    if (distance(now, crystal_point) >= distance(before, crystal_point)) {
                        search.out_of_range = true;
                        continue;
                    }
                }

                // judged as if the obsidian were already there, then the block goes back
                world.assume(candidate_pos, "minecraft:obsidian");
                const float found_efficiency = damage_efficiency(aura, context, *target, point);
                const bool safe_damage = safe(aura, context, point);
                bool reachable = logic::clutch::face_visible(eye, candidate_pos, 1);
                if (reachable) {
                    const auto hit = logic::clutch::closest_hit_point(world, eye, {candidate_pos, 1}, yaw, pitch, kInfinity);
                    reachable = hit && distance(eye, *hit) <= range;
                }
                world.forget(candidate_pos);

                if (found_efficiency > 0.0F && found_efficiency < minimum) {
                    search.low_efficiency = true;
                }
                if (!safe_damage || found_efficiency < minimum || found_efficiency <= best_obsidian_efficiency) {
                    continue;
                }
                if (!reachable) {
                    search.out_of_range = true;
                    continue;
                }
                const Box placement{{x - kCollisionMargin, search_y + 1.0, z - kCollisionMargin},
                                    {x + 1.0 + kCollisionMargin, search_y + 2.0, z + 1.0 + kCollisionMargin}};
                if (!entities_in(context, placement).empty() || would_intersect(aura, context, *target, explosion_face)) {
                    search.blocked = true;
                    continue;
                }
                if (!logic::clutch::face_visible(eye, support, placement_facing)) {
                    search.out_of_range = true;
                    continue;
                }
                const auto support_hit = logic::clutch::closest_hit_point(world, eye, {support, placement_facing}, yaw,
                                                                          pitch, kInfinity);
                if (!support_hit || distance(eye, *support_hit) > range) {
                    search.out_of_range = true;
                    continue;
                }
                const RayHit seen = trace_segment(context, eye, *support_hit);
                if (seen.kind != RayHit::Kind::block || seen.face != placement_facing || !(seen.pos == support)) {
                    search.out_of_range = true;
                    continue;
                }
                best_obsidian_efficiency = found_efficiency;
                best_obsidian = Candidate{{support, placement_facing}, point, found_efficiency, true};
            }
        }
        if (best_direct || best_obsidian || (pass == 0 && target_close)) {
            break;
        }
    }

    std::optional<Candidate> result = best_direct ? best_direct : best_obsidian;
    low_efficiency_ = !result && search.low_efficiency;
    if (result) {
        status_.reset();
    } else if (search.low_efficiency) {
        status_ = "low eff";
    } else if (search.blocked) {
        status_ = "blocked";
    } else if (search.out_of_range) {
        status_ = "out range";
    } else if (search.no_placement) {
        status_ = aura.auto_obsidian() && obsidian_slot == -1 ? "no obsidian" : "no place";
    } else {
        status_ = !aura.auto_obsidian() && !found_base ? "no placement block" : "no candidate";
    }
    return result;
}

void Auto::validate_current(Context& context) {
    if (!current_ || (current_->action == Action::placing_obsidian && placement_sent_)) {
        return;
    }
    const Face face = current_->face;
    if (current_->action == Action::placing_obsidian || current_->action == Action::placing_crystal) {
        if (current_->action == Action::placing_crystal) {
            const double x = face.pos.x;
            const double y = face.pos.y + 1;
            const double z = face.pos.z;
            const Box crystal_box{{x - 0.5, y - 0.01, z - 0.5}, {x + 0.5, y + 2.0, z + 0.5}};
            const auto crystals = crystals_in(context, crystal_box);
            if (!crystals.empty()) {
                current_->action = Action::attacking_crystal;
                current_->crystal = crystals.front()->identifier;
            }
        }
        if (current_->action != Action::attacking_crystal && !has_placement_path(context, face)) {
            status_ = "out range";
            invalidate();
        }
    }

    if (current_ && current_->action == Action::attacking_crystal) {
        const Entity* crystal = current_->crystal ? context.find(*current_->crystal) : nullptr;
        if (crystal == nullptr) {
            invalidate();
        } else {
            const Vec eye = context.eye();
            const RayHit seen = trace_segment(context, eye, interaction_point(face));
            if (logic::clutch::face_visible(eye, face.pos, face.facing) && seen.kind == RayHit::Kind::entity &&
                !seen.entity->crystal) {
                status_ = "blocked";
                invalidate();
            }
            if (current_ && distance(eye, nearest_point(eye, crystal->box)) > 3.0) {
                status_ = "out range";
                invalidate();
            }
        }
    }

    if (current_ && current_->action == Action::placing_crystal && !crystal_base(*context.world, face.pos)) {
        status_ = "no place";
        invalidate();
    }
}

void Auto::tick(const CrystalAura& aura, Context& context) {
    predicted_[0].reset();
    predicted_[1].reset();
    const bool delay_elapsed =
        std::chrono::duration<double, std::milli>(Clock::now() - delay_from_).count() >= aura.delay();
    if (attacked_ && attacked_last_tick_) {
        attacked_ = false;
    }
    attacked_last_tick_ = attacked_;
    crystal_slot_ = find_crystal_slot(context.player);
    if (crystal_slot_ == -1) {
        status_ = "no crystal";
        reset(context.player);
        return;
    }
    validate_current(context);
    update_target(aura, context);
    if (!target_) {
        low_efficiency_ = false;
        status_ = "no target";
        reset(context.player);
        return;
    }
    if (!current_ && delay_elapsed) {
        current_ = find_action(aura, context, 4.0);
        if (!current_) {
            reset(context.player);
            if (!status_) {
                status_ = "no candidate";
            }
            return;
        }
        low_efficiency_ = false;
        status_.reset();
        // even a crystal to break starts as a placement here; the next validation finds it standing there
        current_->action = current_->requires_obsidian ? Action::placing_obsidian : Action::placing_crystal;
    }
    if (!current_) {
        return;
    }
    int required_slot = crystal_slot_;
    if (current_->action == Action::placing_obsidian) {
        required_slot = find_obsidian_slot(context.player);
        if (required_slot == -1) {
            status_ = "no obby";
            invalidate();
            return;
        }
    }
    const int selected = sdk::actor::selected_slot(sdk::Actor::from_address(context.player));
    use_slot_ = aura.blatant() ? required_slot : -1;
    if (aura.blatant()) {
        if (previous_slot_ != -1) {
            sdk::actor::select_slot(sdk::Actor::from_address(context.player), previous_slot_);
            previous_slot_ = -1;
        }
    } else if (selected != required_slot) {
        if (previous_slot_ == -1) {
            previous_slot_ = selected;
        }
        sdk::actor::select_slot(sdk::Actor::from_address(context.player), required_slot);
    }
    validate_action(aura, context);
}

void Auto::aim_at_action(const CrystalAura& aura, Context& context) {
    if (!aura.aims()) {
        turn_.reset();
        return;
    }
    const Vec eye = context.eye();
    const Face face = current_->face;
    float yaw = 0.0F;
    float pitch = 0.0F;
    managed_look(turn_, context.view, yaw, pitch);
    Vec point;
    if (current_->action == Action::attacking_crystal) {
        const auto crystals = crystals_in(context, crystal_search_box(face));
        const bool path = logic::clutch::face_visible(eye, face.pos, face.facing);
        point = interaction_point(face);
        if (!crystals.empty() && !path) {
            const auto& box = crystals.front()->box;
            const Vec center{(box.low[0] + box.high[0]) * 0.5, (box.low[1] + box.high[1]) * 0.5,
                             (box.low[2] + box.high[2]) * 0.5};
            point = blend_aim(center, nearest_point(eye, box), aura.aim_accuracy());
        }
    } else {
        const auto hit = logic::clutch::closest_hit_point(*context.world, eye, {face.pos, face.facing}, yaw, pitch, kInfinity);
        point = hit ? blend_aim(interaction_point(face), *hit, aura.aim_accuracy()) : interaction_point(face);
    }
    aim(turn_, context.view, eye, point, aura.aim_speed(), aura.silent_aim());
}

void Auto::post_tick(const CrystalAura& aura, Context& context) {
    if (pending_remove_) {
        (void)sdk::network::remove_client_actor(*pending_remove_);
        pending_remove_.reset();
    }
    if (!current_) {
        return;
    }
    aim_at_action(aura, context);
    if (!placement_sent_) {
        return;
    }
    if (current_->action == Action::placing_obsidian) {
        const Pos placed = current_->face.pos.offset(current_->face.facing);
        if (live_block(context.player, placed).find("obsidian") != std::string::npos) {
            current_->action = Action::placing_crystal;
            current_->face = {placed, 1};
            aim_at_action(aura, context);
            placement_sent_ = false;
        } else if (Clock::now() - obsidian_sent_at_ >= std::chrono::milliseconds(200)) {
            invalidate();
        }
    } else if (current_->action == Action::placing_crystal) {
        const auto crystals = crystals_in(context, crystal_search_box(current_->face));
        if (!crystals.empty()) {
            current_->action = Action::attacking_crystal;
            current_->crystal = crystals.front()->identifier;
            placement_sent_ = false;
        } else {
            const Vec eye = context.eye();
            const Vec point = interaction_point(current_->face);
            if (distance(eye, point) > 3.0) {
                const Vec now{context.view.x, point.y, context.view.z};
                const Vec before{context.previous.x, point.y, context.previous.z};
                if (distance(now, point) > distance(before, point)) {
                    invalidate();
                }
            }
        }
    }
}

void Auto::attacked(const CrystalAura& aura, std::uintptr_t player, const Attacked& attack) {
    if (aura.predict_attack_velocity() && attack.living && attack.hurt_time <= 13) {
        attacked_ = true;
    }
    if (current_ && current_->action == Action::attacking_crystal && attack.crystal) {
        if (aura.optimization() == CrystalAura::Optimization::predict && !singleplayer(player) && attack.unique_id != 0) {
            pending_remove_ = attack.unique_id;
        }
        current_.reset();
        placement_sent_ = false;
    }
}

CrystalAura::Shown Auto::shown(Context& context) const {
    CrystalAura::Shown shown;
    if (current_) {
        shown.block = std::array<int, 3>{current_->face.pos.x, current_->face.pos.y, current_->face.pos.z};
        shown.block_color = current_->action == Action::attacking_crystal ? kAttackColor
                            : current_->action == Action::placing_crystal ? kPlaceCrystalColor
                                                                           : kObsidianColor;
    }
    const Entity* target = active_target(context);
    if (target != nullptr) {
        shown.has_target = true;
        shown.target_identifier = target->identifier;
        shown.target_feet[0] = static_cast<float>(target->feet.x);
        shown.target_feet[1] = static_cast<float>(target->feet.y);
        shown.target_feet[2] = static_cast<float>(target->feet.z);
        shown.target_radius = target->player ? 0.7F : static_cast<float>(target->box.high[0] - target->box.low[0]);
        shown.target_height = static_cast<float>(target->box.high[1] - target->box.low[1]);
    }
    shown.attacking = current_ && current_->action == Action::attacking_crystal;
    shown.crystal_count = count_crystals(context.player);
    shown.acting = current_.has_value();
    if (!current_ && status_ && (*status_ == "no target" || *status_ == "no crystals" || target != nullptr)) {
        shown.status = *status_;
        shown.show_status = true;
    }
    return shown;
}

std::string Auto::suffix() const {
    if (!current_) {
        return {};
    }
    switch (current_->action) {
    case Action::placing_obsidian:
        return "PLACING_OBSIDIAN";
    case Action::placing_crystal:
        return "PLACING_CRYSTAL";
    case Action::attacking_crystal:
        return "ATTACKING_CRYSTAL";
    }
    return {};
}

}
